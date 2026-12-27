#pragma once

#include "DOF/Config.h"
#include "../ToyBaseUpdatable.h"
#include "../IMatrixToy.h"
#include "../layer/ILayerToy.h"
#include "../layer/MatrixDictionaryBase.h"
#include "../../Cabinet.h"
#include "../ToyList.h"
#include "../../../Log.h"
#include "../../../general/MathExtensions.h"
#include "../../../general/StringExtensions.h"
#include <tinyxml2/tinyxml2.h>
#include <algorithm>
#include <climits>
#include <stdexcept>
#include <vector>
#include <string>

namespace DOF
{

template <typename MatrixElementType> class ToyGroupBase : public ToyBaseUpdatable, public IMatrixToy<MatrixElementType>
{
public:
   ToyGroupBase();
   virtual ~ToyGroupBase();

   const std::vector<std::vector<std::string>>& GetToyNames() const { return m_toyNames; }
   void SetToyNames(const std::vector<std::vector<std::string>>& toyNames) { m_toyNames = toyNames; }
   int GetLayerOffset() const { return m_layerOffset; }
   void SetLayerOffset(int offset) { m_layerOffset = offset; }
   virtual void UpdateOutputs() override;
   virtual void UpdateToy() override;
   virtual void Init(Cabinet* cabinet) override;
   virtual void Reset() override;
   virtual void Finish() override;
   MatrixDictionaryBase<MatrixElementType>& GetLayers() { return m_layers; }
   const MatrixDictionaryBase<MatrixElementType>& GetLayers() const { return m_layers; }
   virtual MatrixElementType* GetLayer(int layerNr) override;
   virtual int GetHeight() const override;
   virtual int GetWidth() const override;
   virtual MatrixElementType GetElement(int layerNr, int x, int y) override;
   virtual void SetElement(int layerNr, int x, int y, const MatrixElementType& value) override;

   bool FromXml(const tinyxml2::XMLElement* element);

private:
   std::vector<std::vector<std::string>> m_toyNames;
   std::vector<std::vector<ILayerToy<MatrixElementType>*>> m_toys;
   int m_layerOffset;
   MatrixDictionaryBase<MatrixElementType> m_layers;
};

template <typename MatrixElementType>
ToyGroupBase<MatrixElementType>::ToyGroupBase()
   : m_layerOffset(0)
{
}

template <typename MatrixElementType> ToyGroupBase<MatrixElementType>::~ToyGroupBase() { }

template <typename MatrixElementType> void ToyGroupBase<MatrixElementType>::UpdateOutputs()
{
   for (const auto& layer : m_layers)
   {
      int layerNr = layer.first + m_layerOffset;

      int height = GetHeight();
      int width = GetWidth();

      for (int y = 0; y < height; y++)
      {
         for (int x = 0; x < width; x++)
         {
            if (m_toys[x][y] != nullptr)
               m_toys[x][y]->GetLayers().GetOrCreateLayer(layerNr, 1)[0] = layer.second[y * width + x];
         }
      }
   }
}

template <typename MatrixElementType> void ToyGroupBase<MatrixElementType>::UpdateToy() { UpdateOutputs(); }

template <typename MatrixElementType> void ToyGroupBase<MatrixElementType>::Init(Cabinet* cabinet)
{
   int colCnt = 0;
   int rowCnt = static_cast<int>(m_toyNames.size());
   if (rowCnt > 0)
   {
      for (const auto& row : m_toyNames)
         colCnt = std::max(colCnt, static_cast<int>(row.size()));
      colCnt = MathExtensions::Limit(colCnt, 1, INT_MAX);
   }
   else
   {
      m_toyNames.push_back({ "" });
      rowCnt = 1;
      colCnt = 1;
   }

   m_toys.assign(colCnt, std::vector<ILayerToy<MatrixElementType>*>(rowCnt, nullptr));

   for (int y = 0; y < rowCnt; y++)
   {
      for (int x = 0; x < colCnt; x++)
      {
         if (static_cast<int>(m_toyNames[y].size()) > x)
            m_toys[x][y] = dynamic_cast<ILayerToy<MatrixElementType>*>(cabinet->GetToys()->FindByName(m_toyNames[y][x]));
      }
   }

   m_layers.Clear();
   m_layers.SetWidth(GetWidth());
   m_layers.SetHeight(GetHeight());
}

template <typename MatrixElementType> void ToyGroupBase<MatrixElementType>::Reset()
{
   m_layers.Clear();
   m_layers.SetWidth(GetWidth());
   m_layers.SetHeight(GetHeight());
}

template <typename MatrixElementType> void ToyGroupBase<MatrixElementType>::Finish()
{
   ToyBaseUpdatable::Finish();
   m_layers.Clear();
   m_toys.clear();
}

template <typename MatrixElementType> MatrixElementType* ToyGroupBase<MatrixElementType>::GetLayer(int layerNr) { return m_layers.GetOrCreateLayer(layerNr); }

template <typename MatrixElementType> int ToyGroupBase<MatrixElementType>::GetHeight() const { return m_toys.empty() ? 0 : static_cast<int>(m_toys[0].size()); }

template <typename MatrixElementType> int ToyGroupBase<MatrixElementType>::GetWidth() const { return static_cast<int>(m_toys.size()); }

template <typename MatrixElementType> MatrixElementType ToyGroupBase<MatrixElementType>::GetElement(int layerNr, int x, int y) { return m_layers.GetElement(layerNr, x, y); }

template <typename MatrixElementType> void ToyGroupBase<MatrixElementType>::SetElement(int layerNr, int x, int y, const MatrixElementType& value)
{
   m_layers.SetElement(layerNr, x, y, value);
}

template <typename MatrixElementType> bool ToyGroupBase<MatrixElementType>::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   const tinyxml2::XMLElement* nameElement = element->FirstChildElement("Name");
   if (nameElement && nameElement->GetText())
      SetName(nameElement->GetText());

   const tinyxml2::XMLElement* toyNamesElement = element->FirstChildElement("ToyNames");
   if (toyNamesElement)
   {
      for (const tinyxml2::XMLElement* rowElement = toyNamesElement->FirstChildElement("Row"); rowElement; rowElement = rowElement->NextSiblingElement("Row"))
      {
         std::vector<std::string> row;
         for (const tinyxml2::XMLElement* columnElement = rowElement->FirstChildElement("Column"); columnElement; columnElement = columnElement->NextSiblingElement("Column"))
            row.push_back(columnElement->GetText() ? columnElement->GetText() : "");
         m_toyNames.push_back(row);
      }
   }

   bool strict = Config::GetInstance()->IsStrictSetup();
   const tinyxml2::XMLElement* layerOffsetElement = element->FirstChildElement("LayerOffset");
   if (layerOffsetElement && layerOffsetElement->GetText())
   {
      try
      {
         const char* text = layerOffsetElement->GetText();
         size_t end = 0;
         int value = std::stoi(text, &end);
         if (strict && !StringExtensions::IsNullOrWhiteSpace(text + end))
            throw std::invalid_argument(text);
         SetLayerOffset(value);
      }
      catch (...)
      {
         Log::Warning(StringExtensions::Build("The value {0} is not valid for {1} of {2}.", layerOffsetElement->GetText(), "LayerOffset", GetName()));
         if (strict)
            return false;
      }
   }

   return true;
}

}
