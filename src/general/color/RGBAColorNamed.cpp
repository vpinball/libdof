#include "RGBAColorNamed.h"
#include "RGBColor.h"
#include <tinyxml2/tinyxml2.h>

namespace DOF
{

RGBAColorNamed::RGBAColorNamed()
   : RGBAColor()
   , m_name("")
{
}

RGBAColorNamed::RGBAColorNamed(const std::string& name, int brightnessRed, int brightnessGreen, int brightnessBlue)
   : RGBAColor(brightnessRed, brightnessGreen, brightnessBlue)
   , m_name(name)
{
}

RGBAColorNamed::RGBAColorNamed(const std::string& name, int brightnessRed, int brightnessGreen, int brightnessBlue, int alpha)
   : RGBAColor(brightnessRed, brightnessGreen, brightnessBlue, alpha)
   , m_name(name)
{
}

RGBAColorNamed::RGBAColorNamed(const std::string& name, const std::string& color)
   : RGBAColor(color)
   , m_name(name)
{
}

RGBAColorNamed::RGBAColorNamed(const std::string& name, const RGBColor& rgbColor)
   : RGBAColor(rgbColor)
   , m_name(name)
{
}

tinyxml2::XMLElement* RGBAColorNamed::ToXml(tinyxml2::XMLDocument& doc) const
{
   tinyxml2::XMLElement* element = doc.NewElement(GetXmlElementName().c_str());

   tinyxml2::XMLElement* hexColorElement = doc.NewElement("HexColor");
   hexColorElement->SetText(GetHexColor().c_str());
   element->InsertEndChild(hexColorElement);

   if (!m_name.empty())
   {
      tinyxml2::XMLElement* nameElement = doc.NewElement("Name");
      nameElement->SetText(m_name.c_str());
      element->InsertEndChild(nameElement);
   }

   return element;
}

bool RGBAColorNamed::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   const tinyxml2::XMLElement* hexColorElement = element->FirstChildElement("HexColor");
   if (hexColorElement && hexColorElement->GetText())
      SetHexColor(hexColorElement->GetText());

   const tinyxml2::XMLElement* nameElement = element->FirstChildElement("Name");
   if (nameElement && nameElement->GetText())
      m_name = nameElement->GetText();

   return true;
}

}