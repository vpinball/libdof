#include "SequentialOutputSettings.h"

#include "../out/Output.h"
#include "../../Log.h"
#include "../../general/StringExtensions.h"
#include <algorithm>
#include <chrono>

namespace DOF
{

SequentialOutputSettings& SequentialOutputSettings::GetInstance()
{
   static SequentialOutputSettings instance;
   return instance;
}

SequentialOutputSettings::~SequentialOutputSettings() { Clear(); }

void SequentialOutputSettings::Clear()
{
   for (SequentialOutputSetting* setting : *this)
      delete setting;
   clear();
}

SequentialOutputDevice* SequentialOutputSettings::GetActiveSequentialDevice(IOutput* currentOutput, int startingDeviceIndex, int currentDeviceIndex)
{
   SequentialOutputDevice* foundActiveDevice = nullptr;

   for (SequentialOutputSetting* sequentialSetting : *this)
   {
      if (!sequentialSetting->IsEnabled())
         continue;

      for (SequentialOutputDevice* device : sequentialSetting->GetSequentialOutputDeviceList())
      {
         if ((currentDeviceIndex + startingDeviceIndex) == device->GetConfigPostfixID() && !device->GetOutputList().empty() && device->GetOutputList()[0] == currentOutput->GetNumber())
         {
            foundActiveDevice = device;
            break;
         }
      }
   }

   return foundActiveDevice;
}

IOutput* SequentialOutputSettings::GetNextOutput(IOutput* currentOutput, int startingDeviceIndex, int currentDeviceIndex)
{
   SequentialOutputDevice* activeSequentialDevice = GetActiveSequentialDevice(currentOutput, startingDeviceIndex, currentDeviceIndex);
   if (!activeSequentialDevice)
      return currentOutput;

   int64_t currentTimeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
   int64_t currentTimeDelta = currentTimeMilliseconds - activeSequentialDevice->GetOutputTimestamp();
   activeSequentialDevice->SetOutputTimestamp(currentTimeMilliseconds);

   Output* newOutput = new Output();
   newOutput->SetOutput(currentOutput->GetOutput());
   newOutput->SetName(currentOutput->GetName());
   newOutput->SetNumber(currentOutput->GetNumber());

   if (activeSequentialDevice->GetOutputList().size() > 1)
   {
      if (currentTimeDelta <= activeSequentialDevice->GetOutputMaxTime())
      {
         if (currentOutput->GetOutput() > 0)
            newOutput->SetNumber(activeSequentialDevice->GetSetNextOutputValue());
         else
            newOutput->SetNumber(activeSequentialDevice->GetOutputList()[activeSequentialDevice->GetOutputIndex()]);

         Log::Write(StringExtensions::Build(
            "SequentialOutputSettings.getnextOutput... retrigger! currenttimeDelta={0}, name = {1}, old number={2}, new number={3}, currentdeviceIndex={4}, value={5}",
            { std::to_string(currentTimeDelta), newOutput->GetName(), std::to_string(currentOutput->GetNumber()), std::to_string(newOutput->GetNumber()), std::to_string(currentDeviceIndex),
               std::to_string(newOutput->GetOutput()) }));
      }
      else
         activeSequentialDevice->SetOutputIndex(0);
   }

   return newOutput;
}

tinyxml2::XMLElement* SequentialOutputSettings::ToXml(tinyxml2::XMLDocument& doc) const
{
   tinyxml2::XMLElement* element = doc.NewElement(GetXmlElementName().c_str());

   for (const SequentialOutputSetting* setting : *this)
   {
      tinyxml2::XMLElement* settingElement = setting->ToXml(doc);
      if (settingElement)
         element->InsertEndChild(settingElement);
   }

   return element;
}

bool SequentialOutputSettings::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   Clear();

   const tinyxml2::XMLElement* settingElement = element->FirstChildElement("SequentialOutputSetting");
   while (settingElement)
   {
      SequentialOutputSetting* setting = new SequentialOutputSetting();
      if (setting->FromXml(settingElement) && std::none_of(begin(), end(), [setting](const SequentialOutputSetting* other) { return other->GetName() == setting->GetName(); }))
      {
         push_back(setting);
      }
      else
      {
         delete setting;
      }

      settingElement = settingElement->NextSiblingElement("SequentialOutputSetting");
   }

   return true;
}

}