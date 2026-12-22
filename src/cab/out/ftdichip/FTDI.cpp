#include "FTDI.h"
#include "../../../Log.h"
#include "../../../general/StringExtensions.h"
#include <algorithm>
#include <cstring>
#include <chrono>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace DOF
{

#ifdef _WIN32
// FTDI's own D2XX driver (ftd2xx.dll), loaded at runtime when installed.
//
// On Windows, FTDI chips normally use FTDI's driver (FTDIBUS), which is also what DOF for VPX 10.8 (DirectOutput.dll)
// and other cabinet tools need. libftdi goes through libusb, which cannot open a device bound to that driver, so with
// it the FT245R boards are listed without serial number and fail to open (see issue #40). When ftd2xx.dll is present,
// the devices are listed and opened through it instead; libftdi stays the fallback when it is missing or finds nothing.
namespace
{
   typedef void* FT_HANDLE_D2XX;
   typedef ULONG FT_STATUS_D2XX;

   struct FT_DEVICE_LIST_INFO_NODE_D2XX
   {
      ULONG Flags;
      ULONG Type;
      ULONG ID;
      DWORD LocId;
      char SerialNumber[16];
      char Description[64];
      FT_HANDLE_D2XX ftHandle;
   };

   constexpr ULONG D2XX_FT245R_ID = (0x0403UL << 16) | 0x6001UL; // VID << 16 | PID, as reported by D2XX

   constexpr ULONG D2XX_FLAG_OPENED = 1;
   constexpr ULONG D2XX_TIMEOUT_MS = 5000; // same as libftdi's default; D2XX itself would wait forever

   // FT_CreateDeviceInfoList builds a process wide list that FT_GetDeviceInfoList copies whole: scans must not overlap
   std::mutex s_d2xxListMutex;

   struct D2XX
   {
      bool loaded = false;
      FT_STATUS_D2XX(WINAPI* CreateDeviceInfoList)(LPDWORD) = nullptr;
      FT_STATUS_D2XX(WINAPI* GetDeviceInfoList)(FT_DEVICE_LIST_INFO_NODE_D2XX*, LPDWORD) = nullptr;
      FT_STATUS_D2XX(WINAPI* OpenEx)(PVOID, DWORD, FT_HANDLE_D2XX*) = nullptr;
      FT_STATUS_D2XX(WINAPI* Close)(FT_HANDLE_D2XX) = nullptr;
      FT_STATUS_D2XX(WINAPI* Read)(FT_HANDLE_D2XX, LPVOID, DWORD, LPDWORD) = nullptr;
      FT_STATUS_D2XX(WINAPI* Write)(FT_HANDLE_D2XX, LPVOID, DWORD, LPDWORD) = nullptr;
      FT_STATUS_D2XX(WINAPI* GetQueueStatus)(FT_HANDLE_D2XX, LPDWORD) = nullptr;
      FT_STATUS_D2XX(WINAPI* SetBitMode)(FT_HANDLE_D2XX, UCHAR, UCHAR) = nullptr;
      FT_STATUS_D2XX(WINAPI* GetBitMode)(FT_HANDLE_D2XX, PUCHAR) = nullptr;
      FT_STATUS_D2XX(WINAPI* SetBaudRate)(FT_HANDLE_D2XX, ULONG) = nullptr;
      FT_STATUS_D2XX(WINAPI* SetTimeouts)(FT_HANDLE_D2XX, ULONG, ULONG) = nullptr;
      FT_STATUS_D2XX(WINAPI* SetLatencyTimer)(FT_HANDLE_D2XX, UCHAR) = nullptr;
      FT_STATUS_D2XX(WINAPI* GetLatencyTimer)(FT_HANDLE_D2XX, PUCHAR) = nullptr;
      FT_STATUS_D2XX(WINAPI* Purge)(FT_HANDLE_D2XX, ULONG) = nullptr;
   };

   template <typename T> bool LoadProc(HMODULE module, const char* name, T& proc)
   {
      proc = reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(module, name)));
      return proc != nullptr;
   }

   // Loaded once, kept for the life of the process
   const D2XX& GetD2XX()
   {
      static const D2XX d2xx = []()
      {
         D2XX d {};
         // FTDI's driver installs ftd2xx.dll in System32, which holds the build matching the process (WOW64 redirects
         // 32 bit processes to SysWOW64). Only System32 is searched, so a DLL placed beside the application is not used.
         HMODULE module = LoadLibraryExW(L"ftd2xx.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
         if (!module)
         {
            Log::Write("FTDI D2XX driver (ftd2xx.dll) not found, using libftdi");
            return d;
         }
         d.loaded = LoadProc(module, "FT_CreateDeviceInfoList", d.CreateDeviceInfoList) && LoadProc(module, "FT_GetDeviceInfoList", d.GetDeviceInfoList)
            && LoadProc(module, "FT_OpenEx", d.OpenEx) && LoadProc(module, "FT_Close", d.Close) && LoadProc(module, "FT_Read", d.Read)
            && LoadProc(module, "FT_Write", d.Write) && LoadProc(module, "FT_GetQueueStatus", d.GetQueueStatus) && LoadProc(module, "FT_SetBitMode", d.SetBitMode) && LoadProc(module, "FT_GetBitMode", d.GetBitMode)
            && LoadProc(module, "FT_SetBaudRate", d.SetBaudRate) && LoadProc(module, "FT_SetTimeouts", d.SetTimeouts)
            && LoadProc(module, "FT_SetLatencyTimer", d.SetLatencyTimer) && LoadProc(module, "FT_GetLatencyTimer", d.GetLatencyTimer)
            && LoadProc(module, "FT_Purge", d.Purge);
         if (!d.loaded)
         {
            Log::Warning("FTDI D2XX driver (ftd2xx.dll) is missing functions, using libftdi");
            FreeLibrary(module);
         }
         else
            Log::Write("FTDI D2XX driver (ftd2xx.dll) loaded");
         return d;
      }();
      return d2xx;
   }

   // FT245R chips seen by the D2XX driver. A chip reported without serial number (D2XX blanks it while the chip is
   // open) is skipped, as it can not be opened by serial. Returns false when the driver is not available.
   bool ListD2XXDevices(std::vector<FTDI::FT_DEVICE_INFO_NODE>& devices)
   {
      devices.clear();
      const D2XX& d2xx = GetD2XX();
      if (!d2xx.loaded)
         return false;
      std::lock_guard<std::mutex> lock(s_d2xxListMutex);
      DWORD count = 0;
      if (d2xx.CreateDeviceInfoList(&count) != 0 || count == 0)
         return true;
      std::vector<FT_DEVICE_LIST_INFO_NODE_D2XX> nodes(count);
      if (d2xx.GetDeviceInfoList(nodes.data(), &count) != 0)
         return true;
      for (DWORD i = 0; i < count && i < nodes.size(); i++)
      {
         const FT_DEVICE_LIST_INFO_NODE_D2XX& node = nodes[i];
         if (node.ID != D2XX_FT245R_ID)
         {
            if (node.ID == 0 && (node.Flags & D2XX_FLAG_OPENED) != 0)
               Log::Warning("FTDI D2XX: skipping an FTDI chip in use by another program");
            continue;
         }
         const std::string serial(node.SerialNumber, strnlen(node.SerialNumber, sizeof(node.SerialNumber)));
         if (serial.empty())
         {
            Log::Warning("FTDI D2XX: skipping an FT245R chip reported without serial number (it may be in use by another program)");
            continue;
         }
         FTDI::FT_DEVICE_INFO_NODE info;
         info.Flags = node.Flags;
         info.Type = node.Type;
         info.ID = node.ID;
         info.LocId = node.LocId;
         info.SerialNumber = serial;
         info.Description = std::string(node.Description, strnlen(node.Description, sizeof(node.Description)));
         info.ftHandle = nullptr;
         devices.push_back(info);
      }
      return true;
   }

   // In synchronous bit-bang mode the chip sends a byte back for every byte written, and stops switching its outputs
   // once those are left unread and the buffers are full. The libftdi path has a reader thread for this; here the bytes
   // already received are dropped before each write, which never waits.
   FT_STATUS_D2XX DropReceived(FT_HANDLE_D2XX handle)
   {
      const D2XX& d2xx = GetD2XX();
      DWORD pending = 0;
      FT_STATUS_D2XX status = d2xx.GetQueueStatus(handle, &pending);
      uint8_t buffer[512];
      while (status == 0 && pending > 0)
      {
         DWORD read = 0;
         status = d2xx.Read(handle, buffer, (std::min)(pending, static_cast<DWORD>(sizeof(buffer))), &read);
         if (read == 0)
            break;
         pending -= (std::min)(pending, read);
      }
      return status;
   }

   // D2XX status codes use the same values as FTDI::FT_STATUS
   FTDI::FT_STATUS FromD2XX(FT_STATUS_D2XX status) { return status <= static_cast<FT_STATUS_D2XX>(FTDI::FT_OTHER_ERROR) ? static_cast<FTDI::FT_STATUS>(status) : FTDI::FT_OTHER_ERROR; }
}
#endif

std::mutex FTDI::s_openMutex;

FTDI::FTDI()
   : m_ftdiContext(nullptr)
   , m_isOpen(false)
   , m_keepReaderAlive(false)
   , m_d2xxHandle(nullptr)
{
   m_ftdiContext = ftdi_new();
   if (!m_ftdiContext)
   {
      Log::Exception("Failed to initialize FTDI context");
   }
}

FTDI::~FTDI()
{
   if (m_isOpen)
   {
      Close();
   }
   if (m_ftdiContext)
   {
      ftdi_free(m_ftdiContext);
   }
}

FTDI::FT_STATUS FTDI::ConvertLibftdiError(int error)
{
   switch (error)
   {
   case 0: return FT_OK;
   case -1: return FT_INVALID_HANDLE;
   case -2: return FT_DEVICE_NOT_FOUND;
   case -3: return FT_DEVICE_NOT_OPENED;
   case -4: return FT_IO_ERROR;
   case -5: return FT_INSUFFICIENT_RESOURCES;
   case -6: return FT_INVALID_PARAMETER;
   case -7: return FT_INVALID_BAUD_RATE;
   default: return FT_OTHER_ERROR;
   }
}

#ifdef _WIN32
// Chips from both drivers, or false when D2XX has none and libftdi alone should answer. Boards are numbered by
// their position, so libftdi's order is kept. A chip bound to FTDI's driver has no serial number in libftdi: the chips
// D2XX found take those places, and any left over go last.
bool FTDI::ListWindowsDevices(std::vector<FT_DEVICE_INFO_NODE>& devices)
{
   std::vector<FT_DEVICE_INFO_NODE> d2xxDevices;
   devices.clear();
   if (!ListD2XXDevices(d2xxDevices) || d2xxDevices.empty())
      return false;

   if (m_ftdiContext)
   {
      struct ftdi_device_list* devlist = nullptr;
      const int result = ftdi_usb_find_all(m_ftdiContext, &devlist, 0x0403, 0x6001);
      if (result < 0)
         Log::Warning(StringExtensions::Build("FTDI device scan through libftdi failed: {0}", ftdi_get_error_string(m_ftdiContext)));
      for (struct ftdi_device_list* curdev = result > 0 ? devlist : nullptr; curdev; curdev = curdev->next)
      {
         FT_DEVICE_INFO_NODE info;
         ReadLibftdiInfo(curdev->dev, info);
         devices.push_back(info);
      }
      if (devlist)
         ftdi_list_free(&devlist);
   }

   for (const FT_DEVICE_INFO_NODE& info : d2xxDevices)
   {
      const auto findSerial = [&devices](const std::string& serial)
      { return std::find_if(devices.begin(), devices.end(), [&serial](const FT_DEVICE_INFO_NODE& device) { return device.SerialNumber == serial; }); };
      if (findSerial(info.SerialNumber) != devices.end())
         continue;
      if (const auto blank = findSerial(""); blank != devices.end())
         *blank = info;
      else
         devices.push_back(info);
   }

   // Unfilled places are kept only where a board follows them
   while (!devices.empty() && devices.back().SerialNumber.empty())
      devices.pop_back();
   return true;
}
#endif

void FTDI::ReadLibftdiInfo(struct libusb_device* device, FT_DEVICE_INFO_NODE& info)
{
   char manufacturer[256] = { 0 };
   char description[256] = { 0 };
   char serial[256] = { 0 };

   ftdi_usb_get_strings(m_ftdiContext, device, manufacturer, 256, description, 256, serial, 256);

   info.SerialNumber = serial;
   info.Description = description;
   info.Type = FT_DEVICE_232R;
   info.ID = 0x0403 | (0x6001 << 16);
   info.LocId = 0;
   info.Flags = 0;
   info.ftHandle = nullptr;
}

FTDI::FT_STATUS FTDI::GetNumberOfDevices(uint32_t& devcount)
{
#ifdef _WIN32
   {
      std::vector<FT_DEVICE_INFO_NODE> devices;
      if (ListWindowsDevices(devices))
      {
         devcount = static_cast<uint32_t>(devices.size());
         return FT_OK;
      }
   }
#endif

   if (!m_ftdiContext)
      return FT_INVALID_HANDLE;

   struct ftdi_device_list* devlist = nullptr;
   int result = ftdi_usb_find_all(m_ftdiContext, &devlist, 0x0403, 0x6001);

   if (result < 0)
   {
      devcount = 0;
      return ConvertLibftdiError(result);
   }

   devcount = static_cast<uint32_t>(result);
   ftdi_list_free(&devlist);
   return FT_OK;
}

FTDI::FT_STATUS FTDI::GetDeviceInfoList(FT_DEVICE_INFO_NODE* devinfo, uint32_t& numdevs)
{
   if (!devinfo)
      return FT_INVALID_PARAMETER;

   const uint32_t capacity = numdevs;

#ifdef _WIN32
   {
      std::vector<FT_DEVICE_INFO_NODE> devices;
      if (ListWindowsDevices(devices))
      {
         numdevs = (std::min)(static_cast<uint32_t>(devices.size()), capacity);
         for (uint32_t i = 0; i < numdevs; ++i)
            devinfo[i] = devices[i];
         return FT_OK;
      }
   }
#endif

   if (!m_ftdiContext)
      return FT_INVALID_PARAMETER;

   struct ftdi_device_list* devlist = nullptr;
   int result = ftdi_usb_find_all(m_ftdiContext, &devlist, 0x0403, 0x6001);

   if (result < 0)
   {
      numdevs = 0;
      return ConvertLibftdiError(result);
   }

   numdevs = (std::min)(static_cast<uint32_t>(result), capacity);

   struct ftdi_device_list* curdev = devlist;
   for (uint32_t i = 0; i < numdevs && curdev; ++i, curdev = curdev->next)
      ReadLibftdiInfo(curdev->dev, devinfo[i]);

   ftdi_list_free(&devlist);
   return FT_OK;
}

FTDI::FT_STATUS FTDI::OpenEx(const std::string& identifier, FT_OPEN_BY dwFlags)
{
   if (m_isOpen)
      Close();

   if (dwFlags != FT_OPEN_BY_SERIAL_NUMBER && dwFlags != FT_OPEN_BY_DESCRIPTION)
      return FT_INVALID_PARAMETER;

   std::lock_guard<std::mutex> lock(s_openMutex);

#ifdef _WIN32
   if (const D2XX& d2xx = GetD2XX(); d2xx.loaded)
   {
      FT_HANDLE_D2XX handle = nullptr;
      const FT_STATUS_D2XX status = d2xx.OpenEx(const_cast<char*>(identifier.c_str()), static_cast<DWORD>(dwFlags), &handle);
      if (status == 0 && handle != nullptr)
      {
         if (d2xx.SetTimeouts(handle, D2XX_TIMEOUT_MS, D2XX_TIMEOUT_MS) != 0)
            Log::Warning(StringExtensions::Build("Could not set the timeouts of FTDI device {0}", identifier));
         m_d2xxHandle = handle;
         m_isOpen = true;
         Log::Write(StringExtensions::Build("Opened FTDI device {0} through the D2XX driver", identifier));
         return FT_OK;
      }
      Log::Write(StringExtensions::Build("Could not open FTDI device {0} through the D2XX driver (status {1}), trying libftdi", identifier, std::to_string(status)));
   }
#endif

   if (!m_ftdiContext)
      return FT_INVALID_HANDLE;

   int result;

   switch (dwFlags)
   {
   case FT_OPEN_BY_SERIAL_NUMBER: result = ftdi_usb_open_desc(m_ftdiContext, 0x0403, 0x6001, nullptr, identifier.c_str()); break;
   case FT_OPEN_BY_DESCRIPTION: result = ftdi_usb_open_desc(m_ftdiContext, 0x0403, 0x6001, identifier.c_str(), nullptr); break;
   default: return FT_INVALID_PARAMETER;
   }

   if (result < 0)
   {
      Log::Write(StringExtensions::Build("Failed to open FTDI device: {0}", ftdi_get_error_string(m_ftdiContext)));
      return ConvertLibftdiError(result);
   }

   m_isOpen = true;
   StartReader();
   return FT_OK;
}

FTDI::FT_STATUS FTDI::Close()
{
#ifdef _WIN32
   if (m_d2xxHandle)
   {
      const FT_STATUS_D2XX status = GetD2XX().Close(m_d2xxHandle);
      m_d2xxHandle = nullptr;
      m_isOpen = false;
      return FromD2XX(status);
   }
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   StopReader();
   int result = ftdi_usb_close(m_ftdiContext);
   m_isOpen = false;

   return ConvertLibftdiError(result);
}

FTDI::FT_STATUS FTDI::Read(uint8_t* ftBuffer, uint32_t dwBytesToRead, uint32_t& dwBytesReturned)
{
#ifdef _WIN32
   if (m_d2xxHandle)
   {
      if (!ftBuffer)
         return FT_INVALID_PARAMETER;
      // Like the libftdi path, return what has been received without waiting for more
      DWORD pending = 0;
      DWORD read = 0;
      FT_STATUS_D2XX status = GetD2XX().GetQueueStatus(m_d2xxHandle, &pending);
      const DWORD count = (std::min)(static_cast<DWORD>(dwBytesToRead), pending);
      if (status == 0 && count > 0)
         status = GetD2XX().Read(m_d2xxHandle, ftBuffer, count, &read);
      dwBytesReturned = status == 0 ? static_cast<uint32_t>(read) : 0;
      return FromD2XX(status);
   }
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   if (!ftBuffer)
      return FT_INVALID_PARAMETER;

   std::lock_guard<std::mutex> lock(m_readLocker);
   uint32_t count = (std::min)(dwBytesToRead, static_cast<uint32_t>(m_readBuffer.size()));
   std::copy(m_readBuffer.begin(), m_readBuffer.begin() + count, ftBuffer);
   m_readBuffer.erase(m_readBuffer.begin(), m_readBuffer.begin() + count);
   dwBytesReturned = count;
   return FT_OK;
}

FTDI::FT_STATUS FTDI::Write(const uint8_t* ftBuffer, uint32_t dwBytesToWrite, uint32_t& dwBytesWritten)
{
#ifdef _WIN32
   if (m_d2xxHandle)
   {
      if (!ftBuffer)
         return FT_INVALID_PARAMETER;
      DWORD written = 0;
      if (const FT_STATUS_D2XX dropped = DropReceived(m_d2xxHandle); dropped != 0)
      {
         dwBytesWritten = 0;
         return FromD2XX(dropped);
      }
      const FT_STATUS_D2XX status = GetD2XX().Write(m_d2xxHandle, const_cast<uint8_t*>(ftBuffer), dwBytesToWrite, &written);
      dwBytesWritten = status == 0 ? static_cast<uint32_t>(written) : 0;
      return FromD2XX(status);
   }
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   if (!ftBuffer)
      return FT_INVALID_PARAMETER;

   int result = ftdi_write_data(m_ftdiContext, const_cast<unsigned char*>(ftBuffer), static_cast<int>(dwBytesToWrite));

   if (result < 0)
   {
      dwBytesWritten = 0;
      return ConvertLibftdiError(result);
   }

   dwBytesWritten = static_cast<uint32_t>(result);
   return FT_OK;
}

FTDI::FT_STATUS FTDI::SetBitMode(uint8_t ucMask, uint8_t ucEnable)
{
#ifdef _WIN32
   if (m_d2xxHandle)
      return FromD2XX(GetD2XX().SetBitMode(m_d2xxHandle, ucMask, ucEnable));
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   int result = ftdi_set_bitmode(m_ftdiContext, ucMask, ucEnable);
   return ConvertLibftdiError(result);
}

FTDI::FT_STATUS FTDI::GetBitMode(uint8_t& ucMode)
{
#ifdef _WIN32
   if (m_d2xxHandle)
   {
      UCHAR mode = 0;
      const FT_STATUS_D2XX status = GetD2XX().GetBitMode(m_d2xxHandle, &mode);
      ucMode = mode;
      return FromD2XX(status);
   }
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   unsigned char mode;
   int result = ftdi_read_pins(m_ftdiContext, &mode);
   ucMode = mode;
   return ConvertLibftdiError(result);
}

FTDI::FT_STATUS FTDI::SetBaudRate(uint32_t dwBaudRate)
{
#ifdef _WIN32
   if (m_d2xxHandle)
      return FromD2XX(GetD2XX().SetBaudRate(m_d2xxHandle, dwBaudRate));
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   int result = ftdi_set_baudrate(m_ftdiContext, static_cast<int>(dwBaudRate));
   return ConvertLibftdiError(result);
}

FTDI::FT_STATUS FTDI::SetTimeouts(uint32_t dwReadTimeout, uint32_t dwWriteTimeout)
{
#ifdef _WIN32
   if (m_d2xxHandle)
      return FromD2XX(GetD2XX().SetTimeouts(m_d2xxHandle, dwReadTimeout, dwWriteTimeout));
#endif

   if (!m_ftdiContext)
      return FT_INVALID_HANDLE;

   m_ftdiContext->usb_read_timeout = static_cast<int>(dwReadTimeout);
   m_ftdiContext->usb_write_timeout = static_cast<int>(dwWriteTimeout);
   return FT_OK;
}

FTDI::FT_STATUS FTDI::SetLatencyTimer(uint8_t ucLatency)
{
#ifdef _WIN32
   if (m_d2xxHandle)
      return FromD2XX(GetD2XX().SetLatencyTimer(m_d2xxHandle, ucLatency));
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   int result = ftdi_set_latency_timer(m_ftdiContext, ucLatency);
   return ConvertLibftdiError(result);
}

FTDI::FT_STATUS FTDI::GetLatencyTimer(uint8_t& ucLatency)
{
#ifdef _WIN32
   if (m_d2xxHandle)
   {
      UCHAR latency = 0;
      const FT_STATUS_D2XX status = GetD2XX().GetLatencyTimer(m_d2xxHandle, &latency);
      ucLatency = latency;
      return FromD2XX(status);
   }
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   unsigned char latency;
   int result = ftdi_get_latency_timer(m_ftdiContext, &latency);
   ucLatency = latency;
   return ConvertLibftdiError(result);
}

FTDI::FT_STATUS FTDI::Purge(uint32_t dwMask)
{
#ifdef _WIN32
   if (m_d2xxHandle)
      return FromD2XX(GetD2XX().Purge(m_d2xxHandle, dwMask & 0x03));
#endif

   if (!m_ftdiContext || !m_isOpen)
      return FT_DEVICE_NOT_OPENED;

   int result = 0;

   if (dwMask & 0x01)
   {
      std::lock_guard<std::mutex> lock(m_readLocker);
      m_readBuffer.clear();
      result = ftdi_tciflush(m_ftdiContext);
      if (result < 0)
         return ConvertLibftdiError(result);
   }

   if (dwMask & 0x02)
   {
      result = ftdi_tcoflush(m_ftdiContext);
      if (result < 0)
         return ConvertLibftdiError(result);
   }

   return FT_OK;
}

void FTDI::StartReader()
{
   StopReader();
   m_keepReaderAlive = true;
   m_readerThread = std::thread(&FTDI::ReaderThreadDoIt, this);
}

void FTDI::StopReader()
{
   m_keepReaderAlive = false;
   if (m_readerThread.joinable())
      m_readerThread.join();
}

void FTDI::ReaderThreadDoIt()
{
   uint8_t buffer[512];

   while (m_keepReaderAlive)
   {
      int result;
      {
         std::lock_guard<std::mutex> lock(m_readLocker);
         result = ftdi_read_data(m_ftdiContext, buffer, sizeof(buffer));
         if (result > 0)
         {
            m_readBuffer.insert(m_readBuffer.end(), buffer, buffer + result);
            if (m_readBuffer.size() > 4096)
               m_readBuffer.erase(m_readBuffer.begin(), m_readBuffer.begin() + (m_readBuffer.size() - 4096));
         }
      }

      if (result < 0)
         std::this_thread::sleep_for(std::chrono::milliseconds(100));
      else if (result == 0)
         std::this_thread::sleep_for(std::chrono::milliseconds(1));
   }
}

}
