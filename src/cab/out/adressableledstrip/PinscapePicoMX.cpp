#include "PinscapePicoMX.h"
#include "../../Cabinet.h"
#include "../../toys/ToyList.h"
#include "../../toys/hardware/LedStrip.h"
#include "../../toys/lwequivalent/LedWizEquivalent.h"
#include "../../../Log.h"
#include "../../../general/Curve.h"
#include "../../../general/CurveList.h"
#include "../../../general/StringExtensions.h"
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <stdexcept>
#include <thread>

namespace DOF
{

PinscapePicoMX::PinscapePicoMX(int number)
   : PinscapePicoMX()
{
   SetNumber(number);
}

PinscapePicoMX::PinscapePicoMX()
   : m_deviceRefreshCycleTimeMs(16)
   , m_number(-1)
   , m_numOutputs(0)
   , m_cumulativeSendTime(0)
   , m_maxSendTime(0)
   , m_numUpdateCycles(0)
   , m_numUpdateRequests(0)
   , m_cumulativeUpdateBytes(0)
   , m_cacheInvalid(true)
   , m_device(nullptr)
{
}

PinscapePicoMX::~PinscapePicoMX() { FinishUpdaterThread(); }

void PinscapePicoMX::SetNumber(int value)
{
   std::lock_guard<std::mutex> lock(m_numberUpdateLocker);

   if (m_number != value)
   {
      if (StringExtensions::IsNullOrWhiteSpace(GetName()) || GetName() == StringExtensions::Build("PinscapePicoMX {0:00}", std::to_string(m_number)))
         SetName(StringExtensions::Build("PinscapePicoMX {0:00}", std::to_string(value)));
   }

   m_number = value;
}

void PinscapePicoMX::ConnectToController()
{
   try
   {
      DisconnectFromController();
   }
   catch (const std::exception& e)
   {
      Log::Warning(e.what());
   }
}

void PinscapePicoMX::DisconnectFromController()
{
   LogTimingStats();

   m_cacheInvalid = true;
   if (!m_device->AllOff(true))
      throw std::runtime_error(StringExtensions::Build("{0} could not send ALL PORTS OFF", GetName()));
}

int PinscapePicoMX::GetNumberOfConfiguredOutputs() { return m_numOutputs; }

void PinscapePicoMX::UpdateOutputs(const std::vector<uint8_t>& newOutputValues)
{
   double dt = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_lastUpdateStartTime).count();
   if (dt < m_deviceRefreshCycleTimeMs)
   {
      std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(m_deviceRefreshCycleTimeMs - dt)));
      if (!m_forceFullTransfer)
      {
         m_transferSkipped = true;
         return;
      }
   }

   m_lastUpdateStartTime = std::chrono::steady_clock::now();

   if (SendUpdateOutputs(newOutputValues))
   {
      m_numUpdateCycles += 1;
      std::chrono::duration<double, std::milli> sendTime = std::chrono::steady_clock::now() - m_lastUpdateStartTime;
      m_cumulativeSendTime += sendTime;
      if (sendTime > m_maxSendTime)
         m_maxSendTime = sendTime;
   }
}

void PinscapePicoMX::LogTimingStats()
{
   if (m_numUpdateCycles != 0)
   {
      char avgTime[32];
      char maxTime[32];
      snprintf(avgTime, sizeof(avgTime), "%.2f", m_cumulativeSendTime.count() / m_numUpdateCycles);
      snprintf(maxTime, sizeof(maxTime), "%.2f", m_maxSendTime.count());
      uint64_t avgReqBytes = m_cumulativeUpdateBytes / m_numUpdateRequests;
      Log::Write(StringExtensions::Build("PinscapePicoMX {0}: {1} USB requests sent in {2} update cycles, average request size {3} bytes, average send time per cycle {4} ms, longest send "
                                         "time {5} ms",
         { GetName(), std::to_string(m_numUpdateRequests), std::to_string(m_numUpdateCycles), std::to_string(avgReqBytes), avgTime, maxTime }));
   }
}

bool PinscapePicoMX::SendUpdateOutputs(const std::vector<uint8_t>& newOutputValues)
{
   int n = (std::min(static_cast<int>(newOutputValues.size()), m_numOutputs) / 3) * 3;

   const bool fullTransfer = m_forceFullTransfer || m_cacheInvalid;
   std::vector<UpdateItem> updates;
   for (int iNew = 0, iLast = 0; iNew < n; iNew += 3, ++iLast)
   {
      int rgb = (newOutputValues[iNew] << 16) | (newOutputValues[iNew + 1] << 8) | (newOutputValues[iNew + 2]);

      if (fullTransfer || rgb != m_lastOutputValuesSent[iLast])
      {
         bool combine = false;
         const LedPort& ledPort = m_ledPorts[iLast];
         if (!updates.empty() && ledPort.configIndex == updates.back().configIndex && ledPort.ledNum == updates.back().lastLed + 1)
         {
            UpdateItem& lastUpdate = updates.back();
            if (rgb == lastUpdate.rgb.back())
            {
               if (lastUpdate.IsRepeating(true))
               {
                  lastUpdate.lastLed = ledPort.ledNum;
                  combine = true;
               }
               else
               {
                  lastUpdate.lastLed -= 1;
                  lastUpdate.rgb.pop_back();
                  updates.push_back({ ledPort.configIndex, ledPort.ledNum - 1, ledPort.ledNum, { rgb } });
                  combine = true;
               }
            }
            else
            {
               if (!lastUpdate.IsRepeating(false) && lastUpdate.Count() < 19)
               {
                  lastUpdate.rgb.push_back(rgb);
                  lastUpdate.lastLed += 1;
                  combine = true;
               }
            }
         }

         if (!combine)
            updates.push_back({ ledPort.configIndex, ledPort.ledNum, ledPort.ledNum, { rgb } });
      }

      m_lastOutputValuesSent[iLast] = rgb;
   }

   m_cacheInvalid = true;

   std::vector<uint8_t> data(62, 0);
   int dataIndex = 0;
   int curConfigIndex = -1;
   int baseLed = 0;
   for (const UpdateItem& update : updates)
   {
      if (update.configIndex != curConfigIndex)
      {
         if (dataIndex != 0)
         {
            SendMXUpdateMessage(data, dataIndex);
            std::fill(data.begin(), data.end(), 0);
         }

         data[0] = update.configIndex;
         dataIndex = 1;
         baseLed = 0;
      }

      int ledDelta = update.firstLed - baseLed;
      int len = (ledDelta < 128 ? 1 : 2) + (update.Count() < 63 ? 1 : 2) + (update.IsRepeating(false) ? 3 : update.Count() * 3);

      int rem = static_cast<int>(data.size()) - dataIndex;
      if (len > rem)
      {
         SendMXUpdateMessage(data, dataIndex);

         std::fill(data.begin(), data.end(), 0);
         data[0] = update.configIndex;
         dataIndex = 1;

         baseLed = 0;
         ledDelta = update.firstLed - baseLed;
      }

      if (ledDelta < 128)
      {
         data[dataIndex++] = static_cast<uint8_t>(ledDelta);
      }
      else
      {
         data[dataIndex++] = static_cast<uint8_t>((ledDelta & 0x7F) | 0x80);
         data[dataIndex++] = static_cast<uint8_t>((ledDelta >> 7) & 0xFF);
      }

      int cnt = update.Count();
      int repeating = update.IsRepeating(false) ? 0x80 : 0x00;
      if (cnt < 63)
      {
         data[dataIndex++] = static_cast<uint8_t>(cnt | repeating);
      }
      else
      {
         data[dataIndex++] = static_cast<uint8_t>((cnt & 0x3F) | repeating | 0x40);
         data[dataIndex++] = static_cast<uint8_t>((cnt >> 6) & 0xFF);
      }

      for (int rgb : update.rgb)
      {
         data[dataIndex++] = static_cast<uint8_t>((rgb >> 16) & 0xFF);
         data[dataIndex++] = static_cast<uint8_t>((rgb >> 8) & 0xFF);
         data[dataIndex++] = static_cast<uint8_t>(rgb & 0xFF);
      }

      baseLed = update.firstLed + cnt - 1;
   }

   if (dataIndex != 0)
      SendMXUpdateMessage(data, dataIndex);

   m_cacheInvalid = false;

   return !updates.empty();
}

void PinscapePicoMX::SendMXUpdateMessage(const std::vector<uint8_t>& data, int bytesUsed)
{
   if (!m_device->DeviceRequest("SET MX LEDS", 0x40, data))
      throw std::runtime_error("PinscapePicoMX SET MX LEDS failed");

   m_numUpdateRequests += 1;
   m_cumulativeUpdateBytes += bytesUsed;
}

bool PinscapePicoMX::VerifySettings() { return true; }

static const LedStripArrangementEnum s_idToArrangement[] = {
   LedStripArrangementEnum::LeftRightTopDown,
   LedStripArrangementEnum::LeftRightTopDown,
   LedStripArrangementEnum::LeftRightBottomUp,
   LedStripArrangementEnum::RightLeftTopDown,
   LedStripArrangementEnum::RightLeftBottomUp,
   LedStripArrangementEnum::TopDownLeftRight,
   LedStripArrangementEnum::TopDownRightLeft,
   LedStripArrangementEnum::BottomUpLeftRight,
   LedStripArrangementEnum::BottomUpRightLeft,
   LedStripArrangementEnum::LeftRightAlternateTopDown,
   LedStripArrangementEnum::LeftRightAlternateBottomUp,
   LedStripArrangementEnum::RightLeftAlternateTopDown,
   LedStripArrangementEnum::RightLeftAlternateBottomUp,
   LedStripArrangementEnum::TopDownAlternateLeftRight,
   LedStripArrangementEnum::TopDownAlternateRightLeft,
   LedStripArrangementEnum::BottomUpAlternateLeftRight,
   LedStripArrangementEnum::BottomUpAlternateRightLeft,
};

static const Curve::CurveTypeEnum s_idToCurve[] = {
   Curve::CurveTypeEnum::Linear,
   Curve::CurveTypeEnum::Linear,
   Curve::CurveTypeEnum::Linear0To224,
   Curve::CurveTypeEnum::Linear0To192,
   Curve::CurveTypeEnum::Linear0To160,
   Curve::CurveTypeEnum::Linear0To128,
   Curve::CurveTypeEnum::Linear0To96,
   Curve::CurveTypeEnum::Linear0To64,
   Curve::CurveTypeEnum::Linear0To32,
   Curve::CurveTypeEnum::Linear0To16,
   Curve::CurveTypeEnum::InvertedLinear,
   Curve::CurveTypeEnum::SwissLizardsLedCurve,
};

bool PinscapePicoMX::UpdateCabinetFromConfig(Cabinet* cabinet, PinscapePico::Device* device, LedWizEquivalent* lweMain, LedWizEquivalent* lweWS2811)
{
   if (device == nullptr)
   {
      Log::Write(StringExtensions::Build("PinscapePicoMX {0} auto-config failed: underlying PinscapePico USB device object is null", GetName()));
      return false;
   }

   m_device = device;

   int nextLedNumber = 1;
   int numPortsAdded = 0;
   int numOutputsAdded = 0;
   for (int index = 0; index < 255; ++index)
   {
      std::vector<uint8_t> reply;
      if (m_device->DeviceQuery(
             "QUERY MX", 0x03, { static_cast<uint8_t>(index) }, reply, [index](const std::vector<uint8_t>& buf) { return buf[1] == 0x03 && buf[2] == index; }, 100))
      {
         uint8_t flags = reply[3];
         bool useWS2811Lwe = ((flags & 0x80) != 0);
         int colorFormatCode = (flags & 0x07);
         RGBOrderEnum colorFormat = RGBOrderEnum::RGB;
         std::string colorFormatName = "RGB";
         switch (colorFormatCode)
         {
         case 1:
            colorFormat = RGBOrderEnum::RGB;
            colorFormatName = "RGB";
            break;
         case 2:
            colorFormat = RGBOrderEnum::RBG;
            colorFormatName = "RBG";
            break;
         case 3:
            colorFormat = RGBOrderEnum::GRB;
            colorFormatName = "GRB";
            break;
         case 4:
            colorFormat = RGBOrderEnum::GBR;
            colorFormatName = "GBR";
            break;
         case 5:
            colorFormat = RGBOrderEnum::BRG;
            colorFormatName = "BRG";
            break;
         case 6:
            colorFormat = RGBOrderEnum::BGR;
            colorFormatName = "BGR";
            break;
         }

         int dofPort = reply[4];
         if (dofPort == 0)
         {
            if (index == 0)
               Log::Write(StringExtensions::Build("PinscapePicoMX {0} auto-config: no valid MX LED layouts were found on the device", GetName()));

            break;
         }

         int width = m_device->ParseReportU16(reply.data(), 5);
         int height = m_device->ParseReportU16(reply.data(), 7);
         uint8_t arrangementID = reply[9];
         uint8_t refreshTime = reply[10];
         uint8_t brightness = reply[11];
         uint8_t fadingCurveID = reply[12];

         if (index == 0 || refreshTime < m_deviceRefreshCycleTimeMs)
            m_deviceRefreshCycleTimeMs = refreshTime;

         LedStripArrangementEnum arrangement = (arrangementID < std::size(s_idToArrangement)) ? s_idToArrangement[arrangementID] : LedStripArrangementEnum::LeftRightTopDown;

         std::string fadingCurveName = "Linear";
         if (fadingCurveID < std::size(s_idToCurve))
         {
            fadingCurveName = Curve::CurveTypeEnumToString(s_idToCurve[fadingCurveID]);
         }
         else if (fadingCurveID >= 128 && fadingCurveID < 255)
         {
            std::string localName = StringExtensions::Build("PinscapePicoMX_{0}_{1}", std::to_string(m_number), std::to_string(fadingCurveID));
            if (cabinet->GetCurves()->Contains(localName))
            {
               fadingCurveName = localName;
            }
            else
            {
               std::vector<uint8_t> fBuf;
               if (m_device->DeviceQuery(
                      "QUERY MX FADING CURVE", 0x04, { fadingCurveID }, fBuf,
                      [fadingCurveID](const std::vector<uint8_t>& buf) { return buf[1] == 0x04 && buf[2] == fadingCurveID; }, 100))
               {
                  uint8_t seq = fBuf[3];
                  if (seq == 0)
                  {
                     localName = std::string(fBuf.begin() + 4, std::find(fBuf.begin() + 4, fBuf.end(), 0));
                     if (cabinet->GetCurves()->Contains(localName))
                     {
                        fadingCurveName = localName;
                     }
                     else
                     {
                        Log::Write(StringExtensions::Build(
                           "PinscapePicoMX ({0}) auto-config: index {1}, referenced fading curve name \"{2}\" not matched; check your cabinet config XML file", m_device->GetUnitName(),
                           std::to_string(index), localName));
                     }
                  }
                  else if (seq >= 1 && seq <= 5)
                  {
                     int completed = 1 << (seq - 1);

                     uint8_t data[256] = { 0 };
                     std::copy_n(fBuf.begin() + 4, seq == 5 ? 16 : 60, data + (seq - 1) * 60);

                     auto endTime = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
                     while (completed != 0x1F)
                     {
                        auto now = std::chrono::steady_clock::now();
                        if (now > endTime)
                           break;

                        uint8_t* dBuf = m_device->ReadUSB(static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(endTime - now).count()));
                        if (dBuf != nullptr && dBuf[1] == 0x04 && dBuf[2] == fadingCurveID && dBuf[3] >= 1 && dBuf[3] <= 5)
                        {
                           seq = dBuf[3];
                           completed |= 1 << (seq - 1);

                           std::copy_n(dBuf + 4, seq == 5 ? 16 : 60, data + (seq - 1) * 60);
                        }
                     }

                     if (completed == 0x1F)
                     {
                        Curve* curve = new Curve();
                        curve->SetData(data);
                        curve->SetName(localName);
                        cabinet->GetCurves()->Add(localName, curve);
                        fadingCurveName = localName;
                        Log::Write(
                           StringExtensions::Build("Pinscape Pico ({0}) auto-config: added user-defined curve with custom data as {1}", m_device->GetUnitName(), localName));
                     }
                     else
                     {
                        Log::Write(
                           StringExtensions::Build("Pinscape Pico ({0}) auto-config: failed querying user-defined curve custom data for {1}", m_device->GetUnitName(), localName));
                     }
                  }
               }
               else
               {
                  Log::Write(StringExtensions::Build("Pinscape Pico ({0}) QUERY MX FADING CURVE failed at index {1}, curve ID {2}", m_device->GetUnitName(), std::to_string(index),
                     std::to_string(fadingCurveID)));
               }
            }
         }

         LedStrip* ledStrip = new LedStrip();
         ledStrip->SetBrightness(brightness);
         ledStrip->SetColorOrder(colorFormat);
         ledStrip->SetFirstLedNumber(nextLedNumber);
         ledStrip->SetHeight(height);
         ledStrip->SetWidth(width);
         ledStrip->SetLedStripArrangement(arrangement);
         ledStrip->SetFadingCurveName(fadingCurveName);
         ledStrip->SetName(StringExtensions::Build("PinscapePicoMX_{0}_{1}", std::to_string(m_number), std::to_string(index + 1)));
         ledStrip->SetOutputControllerName(GetName());
         cabinet->GetToys()->push_back(ledStrip);

         LedWizEquivalent* lwe = lweMain;
         if (useWS2811Lwe)
         {
            lwe = lweWS2811;

            if (lwe == nullptr)
               Log::Write(StringExtensions::Build(
                  "Pinscape Pico ({0}): port is configured as WS2811 device port, but WS2811 virtual device is not configured", m_device->GetUnitName()));
         }

         if (lwe != nullptr)
         {
            LedWizEquivalentOutputList& outputs = lwe->GetOutputs();
            while (LedWizEquivalentOutput* output = outputs.FindByNumber(dofPort))
            {
               outputs.erase(std::find(outputs.begin(), outputs.end(), output));
               delete output;
            }

            LedWizEquivalentOutput* lweo = new LedWizEquivalentOutput();
            lweo->SetOutputName(ledStrip->GetName());
            lweo->SetLedWizEquivalentOutputNumber(dofPort);
            outputs.AddOutput(lweo);
         }

         m_mxPorts.push_back({ static_cast<uint8_t>(index), dofPort, numOutputsAdded, width, height });

         numPortsAdded += 1;
         int numLedsCur = width * height;
         int numOutputsCur = numLedsCur * 3;
         numOutputsAdded += numOutputsCur;
         nextLedNumber += numLedsCur;

         Log::Write(StringExtensions::Build(
            "Pinscape PicoMX auto-config: added MX port at output {0}, {1}x{2} grid, ({3} LEDs, arrangement {4}), serial byte format {5}, brightness {6}%, LWE {7}, LWEO {8}",
            { std::to_string(dofPort), std::to_string(width), std::to_string(height), std::to_string(width * height), std::to_string(arrangementID), colorFormatName,
               std::to_string(brightness), lwe != nullptr ? lwe->GetName() : "none", ledStrip->GetName() }));
      }
      else
      {
         Log::Write(StringExtensions::Build("Pinscape Pico ({0}) QUERY MX failed at index {1}", m_device->GetUnitName(), std::to_string(index)));
         break;
      }
   }

   m_numOutputs = numOutputsAdded;

   m_lastOutputValuesSent.assign(m_numOutputs / 3, -1);

   m_ledPorts.clear();
   for (const MXPort& mx : m_mxPorts)
   {
      for (int l = 1; l <= mx.height * mx.width; ++l)
         m_ledPorts.push_back({ mx.configIndex, l });
   }

   if (numOutputsAdded != 0)
   {
      Log::Write(StringExtensions::Build("PinscapePicoMX auto-config: added {0} MX ports with {1} LEDS total ({2} total channels)", std::to_string(numPortsAdded),
         std::to_string(numOutputsAdded / 3), std::to_string(numOutputsAdded)));
   }

   return numOutputsAdded != 0;
}

}
