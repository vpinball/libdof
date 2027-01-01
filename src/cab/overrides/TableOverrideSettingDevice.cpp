#include "TableOverrideSettingDevice.h"
#include "../../Log.h"
#include "../../general/StringExtensions.h"
#include <algorithm>
#include <sstream>

namespace DOF
{

TableOverrideSettingDevice::TableOverrideSettingDevice()
   : m_configPostfixID(0)
   , m_outputPercent(0)
{
}

TableOverrideSettingDevice::TableOverrideSettingDevice(const std::string& name, int configPostfixID, const std::string& outputs, int outputPercent)
   : m_name(name)
   , m_configPostfixID(configPostfixID)
   , m_outputPercent(outputPercent)
{
   Log::Write(StringExtensions::Build("TableOverrideSettingDevice constructor...name={0}", name));
   SetOutputs(outputs);
}

TableOverrideSettingDevice::~TableOverrideSettingDevice() { }

void TableOverrideSettingDevice::SetOutputs(const std::string& outputs)
{
   m_outputs = outputs;
   ParseOutputs();
}

bool TableOverrideSettingDevice::FromXml(const tinyxml2::XMLElement* element)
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

   const tinyxml2::XMLElement* percentElement = element->FirstChildElement("OutputPercent");
   if (percentElement)
      percentElement->QueryIntText(&m_outputPercent);

   return true;
}

void TableOverrideSettingDevice::ParseOutputs()
{
   m_outputList.clear();

   if (m_outputs.empty())
      return;

   std::stringstream ss(m_outputs);
   std::string item;

   while (std::getline(ss, item, ','))
   {
      item.erase(0, item.find_first_not_of(" \t"));
      item.erase(item.find_last_not_of(" \t") + 1);

      if (!item.empty())
      {
         try
         {
            int output = std::stoi(item);
            m_outputList.push_back(output);
         }
         catch (const std::exception& e)
         {
            Log::Write(StringExtensions::Build("Failed to parse output '{0}' in TableOverrideSettingDevice: {1}", item, std::string(e.what())));
         }
      }
   }
}

}