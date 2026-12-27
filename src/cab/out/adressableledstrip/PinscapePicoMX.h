#pragma once

#include "../OutputControllerCompleteBase.h"
#include "../pspico/PinscapePico.h"
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace DOF
{

class Cabinet;
class LedWizEquivalent;

class PinscapePicoMX : public OutputControllerCompleteBase
{
public:
   PinscapePicoMX(int number);
   PinscapePicoMX();
   virtual ~PinscapePicoMX();

   int GetNumber() const { return m_number; }
   void SetNumber(int value);

   bool UpdateCabinetFromConfig(Cabinet* cabinet, PinscapePico::Device* device, LedWizEquivalent* lweMain, LedWizEquivalent* lweWS2811);

   PinscapePico::Device* GetDevice() const { return m_device; }
   void SetDevice(PinscapePico::Device* device) { m_device = device; }

   virtual std::string GetXmlElementName() const override { return "PinscapePicoMX"; }

protected:
   virtual void ConnectToController() override;
   virtual void DisconnectFromController() override;
   virtual int GetNumberOfConfiguredOutputs() override;
   virtual void UpdateOutputs(const std::vector<uint8_t>& newOutputValues) override;
   bool SendUpdateOutputs(const std::vector<uint8_t>& newOutputValues);
   virtual bool VerifySettings() override;

   int m_deviceRefreshCycleTimeMs;
   std::vector<int> m_lastOutputValuesSent;

private:
   struct MXPort
   {
      uint8_t configIndex;
      int dofPort;
      int firstOutputIndex;
      int width;
      int height;
   };

   struct LedPort
   {
      uint8_t configIndex;
      int ledNum;
   };

   struct UpdateItem
   {
      uint8_t configIndex;
      int firstLed;
      int lastLed;
      std::vector<int> rgb;

      bool IsRepeating(bool resultIfSingle) const { return lastLed == firstLed ? resultIfSingle : rgb.size() == 1; }
      int Count() const { return lastLed - firstLed + 1; }
   };

   void LogTimingStats();
   void SendMXUpdateMessage(const std::vector<uint8_t>& data, int bytesUsed);

   std::mutex m_numberUpdateLocker;
   int m_number;
   std::chrono::steady_clock::time_point m_lastUpdateStartTime;
   int m_numOutputs;
   std::vector<MXPort> m_mxPorts;
   std::vector<LedPort> m_ledPorts;
   std::chrono::duration<double, std::milli> m_cumulativeSendTime;
   std::chrono::duration<double, std::milli> m_maxSendTime;
   uint64_t m_numUpdateCycles;
   uint64_t m_numUpdateRequests;
   uint64_t m_cumulativeUpdateBytes;
   bool m_cacheInvalid;
   PinscapePico::Device* m_device;
};

}
