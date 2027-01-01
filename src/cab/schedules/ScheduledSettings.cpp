#include "ScheduledSettings.h"
#include "ScheduledSettingDevice.h"
#include "../out/IOutput.h"
#include "../out/Output.h"
#include "../../Log.h"
#include "../../general/StringExtensions.h"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace DOF
{

ScheduledSettings& ScheduledSettings::GetInstance()
{
   static ScheduledSettings instance;
   return instance;
}

ScheduledSettings::~ScheduledSettings() { Clear(); }

void ScheduledSettings::Clear()
{
   for (ScheduledSetting* setting : *this)
      delete setting;
   clear();
   m_cacheList.clear();
}

ScheduledSetting* ScheduledSettings::GetActiveSchedule(const std::string& configPostfixID, int outputNumber) const
{
   return GetActiveSchedule(configPostfixID, outputNumber, std::chrono::system_clock::now());
}

ScheduledSetting* ScheduledSettings::GetActiveSchedule(const std::string& configPostfixID, int outputNumber, const std::chrono::system_clock::time_point& now) const { return nullptr; }

uint8_t ScheduledSettings::GetNewRecalculatedOutput(const std::string& configPostfixID, int outputNumber, uint8_t originalOutput) const
{
   return GetNewRecalculatedOutput(configPostfixID, outputNumber, originalOutput, std::chrono::system_clock::now());
}

uint8_t ScheduledSettings::GetNewRecalculatedOutput(const std::string& configPostfixID, int outputNumber, uint8_t originalOutput, const std::chrono::system_clock::time_point& now) const
{
   return originalOutput;
}

tinyxml2::XMLElement* ScheduledSettings::ToXml(tinyxml2::XMLDocument& doc) const
{
   tinyxml2::XMLElement* element = doc.NewElement(GetXmlElementName().c_str());

   for (const ScheduledSetting* setting : *this)
   {
      tinyxml2::XMLElement* settingElement = setting->ToXml(doc);
      if (settingElement)
         element->InsertEndChild(settingElement);
   }

   return element;
}

bool ScheduledSettings::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   Clear();

   const tinyxml2::XMLElement* settingElement = element->FirstChildElement("ScheduledSetting");
   while (settingElement)
   {
      ScheduledSetting* setting = new ScheduledSetting();
      if (setting->FromXml(settingElement) && std::none_of(begin(), end(), [setting](const ScheduledSetting* other) { return other->GetName() == setting->GetName(); }))
      {
         push_back(setting);
      }
      else
      {
         delete setting;
      }

      settingElement = settingElement->NextSiblingElement("ScheduledSetting");
   }

   return true;
}

ScheduledSettingDevice* ScheduledSettings::GetActiveSchedule(IOutput* currentOutput, bool recalculateOutputValue, int startingDeviceIndex, int currentDeviceIndex)
{
   if (!currentOutput)
      return nullptr;

   std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
   int deviceID = startingDeviceIndex + currentDeviceIndex;

   ScheduledSettingDevice* foundActiveDevice = nullptr;
   ScheduledSetting* foundActiveSchedule = nullptr;

   for (ScheduledSetting* scheduledSetting : *this)
   {
      if (!scheduledSetting->IsEnabled() || !scheduledSetting->IsTimeInRange(now))
         continue;

      for (ScheduledSettingDevice* device : scheduledSetting->GetScheduledSettingDeviceList())
      {
         const std::vector<int>& outputList = device->GetOutputList();
         if (device->GetConfigPostfixID() == deviceID && std::find(outputList.begin(), outputList.end(), currentOutput->GetNumber()) != outputList.end())
         {
            foundActiveDevice = device;
            foundActiveSchedule = scheduledSetting;
            break;
         }
      }
   }

   if (foundActiveDevice && recalculateOutputValue)
   {
      double strengthFactor = foundActiveDevice->GetOutputPercent() / 100.0f;
      int originalValue = currentOutput->GetOutput();
      uint8_t newValue = static_cast<uint8_t>(std::clamp(std::nearbyint(originalValue * strengthFactor), 0.0, 255.0));

      if (std::find(m_cacheList.begin(), m_cacheList.end(), foundActiveDevice) == m_cacheList.end())
      {
         m_cacheList.push_back(foundActiveDevice);

         if (originalValue != 0)
         {
            std::ostringstream strength;
            strength << strengthFactor;
            Log::Write(StringExtensions::Build("ScheduledSettings.GetActiveSchedule: found active schedule: {0} [{1}-{2}] at channel #{3} on device config {4}, applying strength multiplier: {5}, old value={6}, new value={7}",
               { foundActiveSchedule->GetName(), foundActiveSchedule->GetClockStart(), foundActiveSchedule->GetClockEnd(), std::to_string(currentOutput->GetNumber()), foundActiveDevice->GetName(), strength.str(),
                  std::to_string(originalValue), std::to_string(newValue) }));
         }
      }

      if (foundActiveDevice->GetOutputPercent() != 100)
         currentOutput->SetOutput(newValue);
   }

   return foundActiveDevice;
}

IOutput* ScheduledSettings::GetNewRecalculatedOutput(IOutput* currentOutput, int startingDeviceIndex, int currentDeviceIndex)
{
   if (currentOutput->GetOutput() != 0)
   {
      Output* newOutput = new Output();
      newOutput->SetOutput(currentOutput->GetOutput());
      newOutput->SetNumber(currentOutput->GetNumber());

      ScheduledSettingDevice* activeScheduleDevice = GetActiveSchedule(newOutput, true, startingDeviceIndex, currentDeviceIndex);

      if (activeScheduleDevice)
         return newOutput;
      else
      {
         delete newOutput;
         return currentOutput;
      }
   }
   else
   {
      return currentOutput;
   }
}

}