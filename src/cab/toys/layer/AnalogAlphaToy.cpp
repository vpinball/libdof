#include "AnalogAlphaToy.h"
#include "../../Cabinet.h"
#include "../../out/IOutput.h"
#include "../../../Log.h"
#include "../../../general/StringExtensions.h"
#include "../../CabinetOutputList.h"
#include "../../../general/CurveList.h"
#include "AlphaMappingTable.h"

#include <algorithm>

namespace DOF
{

AnalogAlphaToy::AnalogAlphaToy()
   : m_output(nullptr)
   , m_outputName("")
   , m_fadingCurveName("Linear")
   , m_cabinet(nullptr)
{
}

AnalogAlphaToy::~AnalogAlphaToy() { }

void AnalogAlphaToy::Init(Cabinet* cabinet)
{
   m_cabinet = cabinet;
   InitOutputs(cabinet);
   InitFadingCurve(cabinet);
}

void AnalogAlphaToy::InitOutputs(Cabinet* cabinet)
{
   if (cabinet->GetOutputs()->Contains(m_outputName))
      m_output = cabinet->GetOutputs()->GetByName(m_outputName);
   else
      m_output = nullptr;
}

void AnalogAlphaToy::Reset()
{
   m_layers.Clear();
   if (m_output != nullptr)
      m_output->SetOutput(0);
}

void AnalogAlphaToy::Finish()
{
   Log::Debug(StringExtensions::Build("Finishing AnalogAlphaToy: {0}", GetName()));
   Reset();
   m_cabinet = nullptr;
}

void AnalogAlphaToy::UpdateToy() { UpdateOutputs(); }

void AnalogAlphaToy::UpdateOutputs()
{
   if (m_output != nullptr)
      m_output->SetOutput(m_fadingCurve.MapValue(GetResultingValue()));
}

int AnalogAlphaToy::GetResultingValue()
{
   if (m_layers.GetLayerNumbers().size() > 0)
   {
      float value = 0;

      std::vector<int> layerNumbers = m_layers.GetLayerNumbers();
      for (int layerNumber : layerNumbers)
      {
         AnalogAlpha* layer = m_layers.GetLayer(layerNumber, 1);
         if (layer != nullptr)
         {
            const AnalogAlpha& layerValue = layer[0];
            int alpha = layerValue.GetAlpha();
            int val = layerValue.GetValue();
            if (alpha != 0)
            {
               float oldValue = AlphaMappingTable::AlphaMapping[255 - alpha][static_cast<int>(value)];
               float newValue = AlphaMappingTable::AlphaMapping[alpha][layerValue.GetValue()];
               value = oldValue + newValue;
            }
         }
      }

      return static_cast<int>(value);
   }
   else
   {
      return 0;
   }
}

bool AnalogAlphaToy::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   auto load = [&](const char* name, auto setter)
   {
      const tinyxml2::XMLElement* elem = element->FirstChildElement(name);
      if (elem && elem->GetText())
         setter(std::string(elem->GetText()));
   };

   load("Name", [this](const std::string& v) { SetName(v); });
   load("OutputName", [this](const std::string& v) { SetOutputName(v); });
   load("FadingCurveName", [this](const std::string& v) { SetFadingCurveName(v); });
   return true;
}

void AnalogAlphaToy::InitFadingCurve(Cabinet* cabinet)
{
   if (cabinet->GetCurves()->Contains(m_fadingCurveName))
      m_fadingCurve = *cabinet->GetCurves()->GetByName(m_fadingCurveName);
   else if (!StringExtensions::IsNullOrWhiteSpace(m_fadingCurveName))
   {
      if (Curve::CurveTypeEnumToString(Curve::StringToCurveTypeEnum(m_fadingCurveName)) == m_fadingCurveName)
         m_fadingCurve = Curve(Curve::StringToCurveTypeEnum(m_fadingCurveName));
      else
      {
         m_fadingCurve = Curve(Curve::CurveTypeEnum::Linear);
         m_fadingCurve.SetName(m_fadingCurveName);
         cabinet->GetCurves()->Add(m_fadingCurveName, new Curve(m_fadingCurve));
      }
   }
   else
      m_fadingCurve = Curve(Curve::CurveTypeEnum::Linear);
}

}