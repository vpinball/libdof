#include "TableOverrideSetting.h"
#include "../../Log.h"
#include "../../general/StringExtensions.h"
#include <algorithm>
#include <sstream>

namespace DOF
{

TableOverrideSetting::TableOverrideSetting()
   : m_enabled(false)
   , m_activeSetting(false)
{
}

TableOverrideSetting::TableOverrideSetting(const std::string& name, bool enabled)
   : m_name(name)
   , m_enabled(enabled)
   , m_activeSetting(false)
{
   Log::Write(StringExtensions::Build("TableOverrideSetting constructor...name={0}", name));
}

TableOverrideSetting::~TableOverrideSetting() { ClearTableOverrideSettingDevices(); }

void TableOverrideSetting::SetRoms(const std::string& roms)
{
   m_roms = roms;
   ParseRoms();
}

void TableOverrideSetting::ParseRoms()
{
   m_romList.clear();

   if (m_roms.empty())
      return;

   std::stringstream ss(m_roms);
   std::string item;

   while (std::getline(ss, item, ','))
   {
      item.erase(0, item.find_first_not_of(" \t"));
      item.erase(item.find_last_not_of(" \t") + 1);

      if (!item.empty())
      {
         m_romList.push_back(item);
      }
   }
}

void TableOverrideSetting::SetTables(const std::string& tables)
{
   m_tables = tables;
   ParseTables();
}

void TableOverrideSetting::ParseTables()
{
   m_tableList.clear();

   if (m_tables.empty())
      return;

   std::stringstream ss(m_tables);
   std::string item;

   while (std::getline(ss, item, ','))
   {
      item.erase(0, item.find_first_not_of(" \t"));
      item.erase(item.find_last_not_of(" \t") + 1);

      if (!item.empty())
      {
         m_tableList.push_back(item);
      }
   }
}

bool TableOverrideSetting::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   const tinyxml2::XMLElement* nameElement = element->FirstChildElement("Name");
   if (nameElement && nameElement->GetText())
      m_name = nameElement->GetText();

   const tinyxml2::XMLElement* enabledElement = element->FirstChildElement("Enabled");
   if (enabledElement && enabledElement->GetText())
      StringExtensions::TryParseBoolean(enabledElement->GetText(), m_enabled);

   const tinyxml2::XMLElement* romsElement = element->FirstChildElement("Roms");
   if (romsElement && romsElement->GetText())
      SetRoms(romsElement->GetText());

   const tinyxml2::XMLElement* tablesElement = element->FirstChildElement("Tables");
   if (tablesElement && tablesElement->GetText())
      SetTables(tablesElement->GetText());

   const tinyxml2::XMLElement* devicesElement = element->FirstChildElement("TableOverrideSettingDeviceList");
   if (devicesElement)
   {
      for (const tinyxml2::XMLElement* deviceElement = devicesElement->FirstChildElement("TableOverrideSettingDevice"); deviceElement;
         deviceElement = deviceElement->NextSiblingElement("TableOverrideSettingDevice"))
      {
         TableOverrideSettingDevice* device = new TableOverrideSettingDevice();
         if (device->FromXml(deviceElement))
            AddTableOverrideSettingDevice(device);
         else
            delete device;
      }
   }

   return true;
}

void TableOverrideSetting::AddTableOverrideSettingDevice(TableOverrideSettingDevice* device)
{
   if (device)
   {
      m_tableOverrideSettingDeviceList.push_back(device);
   }
}

void TableOverrideSetting::ClearTableOverrideSettingDevices()
{
   for (auto* device : m_tableOverrideSettingDeviceList)
   {
      delete device;
   }
   m_tableOverrideSettingDeviceList.clear();
}

}