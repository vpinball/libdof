#include "SequentialOutputSetting.h"
#include "../../general/StringExtensions.h"
#include <tinyxml2/tinyxml2.h>

namespace DOF
{

SequentialOutputDevice::SequentialOutputDevice()
   : m_configPostfixID(0)
   , m_outputMaxTime(0)
   , m_outputTimestamp(0)
   , m_outputIndex(0)
{
}

void SequentialOutputDevice::SetOutputs(const std::string& value)
{
   m_outputs = value;
   m_outputList.clear();
   for (const std::string& part : StringExtensions::Split(value, { ',' }))
   {
      int number = 0;
      if (StringExtensions::TryParseInt(part, number))
         m_outputList.push_back(number);
   }
}

int SequentialOutputDevice::GetSetNextOutputValue()
{
   m_outputIndex++;

   if (m_outputIndex == static_cast<int>(m_outputList.size()))
      m_outputIndex = 0;

   return m_outputList[m_outputIndex];
}

tinyxml2::XMLElement* SequentialOutputDevice::ToXml(tinyxml2::XMLDocument& doc) const
{
   tinyxml2::XMLElement* element = doc.NewElement(GetXmlElementName().c_str());

   tinyxml2::XMLElement* nameElement = doc.NewElement("Name");
   nameElement->SetText(m_name.c_str());
   element->InsertEndChild(nameElement);

   tinyxml2::XMLElement* configElement = doc.NewElement("ConfigPostfixID");
   configElement->SetText(m_configPostfixID);
   element->InsertEndChild(configElement);

   tinyxml2::XMLElement* outputsElement = doc.NewElement("Outputs");
   outputsElement->SetText(m_outputs.c_str());
   element->InsertEndChild(outputsElement);

   tinyxml2::XMLElement* maxTimeElement = doc.NewElement("OutputMaxTime");
   maxTimeElement->SetText(m_outputMaxTime);
   element->InsertEndChild(maxTimeElement);

   return element;
}

bool SequentialOutputDevice::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   const tinyxml2::XMLElement* nameElement = element->FirstChildElement("Name");
   if (nameElement && nameElement->GetText())
      m_name = nameElement->GetText();

   const tinyxml2::XMLElement* configElement = element->FirstChildElement("ConfigPostfixID");
   if (configElement)
      configElement->QueryIntText(&m_configPostfixID);

   const tinyxml2::XMLElement* outputsElement = element->FirstChildElement("Outputs");
   if (outputsElement && outputsElement->GetText())
      SetOutputs(outputsElement->GetText());

   const tinyxml2::XMLElement* maxTimeElement = element->FirstChildElement("OutputMaxTime");
   if (maxTimeElement)
      maxTimeElement->QueryIntText(&m_outputMaxTime);

   return true;
}

SequentialOutputSetting::SequentialOutputSetting()
   : m_enabled(false)
{
}

SequentialOutputSetting::~SequentialOutputSetting() { ClearDevices(); }

void SequentialOutputSetting::ClearDevices()
{
   for (SequentialOutputDevice* device : m_sequentialOutputDeviceList)
      delete device;
   m_sequentialOutputDeviceList.clear();
}

tinyxml2::XMLElement* SequentialOutputSetting::ToXml(tinyxml2::XMLDocument& doc) const
{
   tinyxml2::XMLElement* element = doc.NewElement(GetXmlElementName().c_str());

   tinyxml2::XMLElement* nameElement = doc.NewElement("Name");
   nameElement->SetText(m_name.c_str());
   element->InsertEndChild(nameElement);

   tinyxml2::XMLElement* enabledElement = doc.NewElement("Enabled");
   enabledElement->SetText(m_enabled);
   element->InsertEndChild(enabledElement);

   tinyxml2::XMLElement* devicesElement = doc.NewElement("SequentialOutputDeviceList");
   for (const SequentialOutputDevice* device : m_sequentialOutputDeviceList)
      devicesElement->InsertEndChild(device->ToXml(doc));
   element->InsertEndChild(devicesElement);

   return element;
}

bool SequentialOutputSetting::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   ClearDevices();

   const tinyxml2::XMLElement* nameElement = element->FirstChildElement("Name");
   if (nameElement && nameElement->GetText())
      m_name = nameElement->GetText();

   const tinyxml2::XMLElement* enabledElement = element->FirstChildElement("Enabled");
   if (enabledElement && enabledElement->GetText())
      StringExtensions::TryParseBoolean(enabledElement->GetText(), m_enabled);

   const tinyxml2::XMLElement* devicesElement = element->FirstChildElement("SequentialOutputDeviceList");
   if (devicesElement)
   {
      for (const tinyxml2::XMLElement* deviceElement = devicesElement->FirstChildElement("SequentialOutputDevice"); deviceElement;
         deviceElement = deviceElement->NextSiblingElement("SequentialOutputDevice"))
      {
         SequentialOutputDevice* device = new SequentialOutputDevice();
         if (device->FromXml(deviceElement))
            m_sequentialOutputDeviceList.push_back(device);
         else
            delete device;
      }
   }

   return true;
}

}
