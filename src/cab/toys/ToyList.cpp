#include "ToyList.h"
#include "DOF/Config.h"
#include "IToyUpdatable.h"
#include "../Cabinet.h"
#include "hardware/GearMotor.h"
#include "hardware/Lamp.h"
#include "hardware/LedStrip.h"
#include "hardware/Motor.h"
#include "hardware/RGBLed.h"
#include "hardware/Shaker.h"
#include "layer/AnalogAlphaToy.h"
#include "layer/RGBAToy.h"
#include "lwequivalent/LedWizEquivalent.h"
#include "virtual/AnalogAlphaToyGroup.h"
#include "virtual/RGBAToyGroup.h"
#include "../../Log.h"
#include "../../general/StringExtensions.h"

#include <algorithm>
#include <stdexcept>

namespace DOF
{

ToyList::ToyList() { }

ToyList::~ToyList()
{
   for (IToy* toy : *this)
      delete toy;
   clear();
}

void ToyList::Init(Cabinet* cabinet)
{
   Log::Write(StringExtensions::Build("Initializing {0} toys", std::to_string(size())));

   for (IToy* toy : *this)
   {
      if (toy != nullptr)
      {
         try
         {
            toy->Init(cabinet);
         }
         catch (const std::exception& e)
         {
            Log::Exception(StringExtensions::Build("Error initializing toy {0}: {1}", toy->GetName(), e.what()));
         }
      }
   }
}

void ToyList::Reset()
{
   Log::Write(StringExtensions::Build("Resetting {0} toys", std::to_string(size())));

   for (IToy* toy : *this)
   {
      if (toy != nullptr)
      {
         try
         {
            toy->Reset();
         }
         catch (const std::exception& e)
         {
            Log::Exception(StringExtensions::Build("Error resetting toy {0}: {1}", toy->GetName(), e.what()));
         }
      }
   }
}

void ToyList::Finish()
{
   Log::Write(StringExtensions::Build("Finishing {0} toys", std::to_string(size())));

   std::string failures;
   bool failed = false;
   for (IToy* toy : *this)
   {
      if (toy != nullptr)
      {
         std::string error;
         try
         {
            toy->Finish();
            continue;
         }
         catch (const std::exception& e)
         {
            error = e.what();
         }
         catch (...)
         {
            error = "unknown exception";
         }
         failed = true;
         Log::Exception(StringExtensions::Build("Error finishing toy {0}: {1}", toy->GetName(), error));
         failures += (failures.empty() ? "" : "; ") + toy->GetName() + ": " + error;
      }
   }
   if (failed)
      throw std::runtime_error("Toys failed to finish: " + failures);
}

void ToyList::UpdateToys()
{
   for (IToy* toy : *this)
   {
      if (toy != nullptr)
      {
         IToyUpdatable* updatableToy = dynamic_cast<IToyUpdatable*>(toy);
         if (updatableToy != nullptr)
         {
            try
            {
               updatableToy->UpdateToy();
            }
            catch (const std::exception& e)
            {
               Log::Exception(StringExtensions::Build("Error updating toy {0}: {1}", toy->GetName(), e.what()));
            }
         }
      }
   }
}

void ToyList::UpdateOutputs() { UpdateToys(); }

IToy* ToyList::FindByName(const std::string& name) const
{
   for (IToy* toy : *this)
   {
      if (toy != nullptr && toy->GetName() == name)
         return toy;
   }
   return nullptr;
}

void ToyList::AddToy(IToy* toy)
{
   if (toy == nullptr)
      return;

   if (FindByName(toy->GetName()) != nullptr)
   {
      Log::Warning(StringExtensions::Build("Toy with name {0} already exists", toy->GetName()));
      return;
   }

   push_back(toy);
   Log::Debug(StringExtensions::Build("Added toy: {0}", toy->GetName()));
}

bool ToyList::RemoveToy(IToy* toy, bool deleteToy)
{
   if (toy == nullptr)
      return false;

   auto it = std::find(begin(), end(), toy);
   if (it != end())
   {
      Log::Write(StringExtensions::Build("Removed toy: {0}", toy->GetName()));
      erase(it);

      if (deleteToy)
         delete toy;
      return true;
   }

   return false;
}

bool ToyList::RemoveToy(const std::string& name, bool deleteToy)
{
   IToy* toy = FindByName(name);
   if (toy != nullptr)
      return RemoveToy(toy, deleteToy);

   return false;
}

bool ToyList::Contains(const std::string& name) const { return FindByName(name) != nullptr; }

void ToyList::WriteXml() { Log::Write("ToyList::WriteXml not yet implemented"); }

bool ToyList::FromXml(const tinyxml2::XMLElement* element)
{
   if (!element)
      return false;

   for (const tinyxml2::XMLElement* toyElement = element->FirstChildElement(); toyElement; toyElement = toyElement->NextSiblingElement())
   {
      std::string typeName = toyElement->Name();
      auto load = [&](auto* toy)
      {
         bool loaded = toy->FromXml(toyElement);
         if (loaded && !Contains(toy->GetName()))
            push_back(toy);
         else
            delete toy;
         if (!loaded)
         {
            Log::Warning(StringExtensions::Build("Failed to load toy from XML: {0}", typeName));
            if (Config::GetInstance()->IsStrictSetup())
               throw std::runtime_error(StringExtensions::Build("the toy {0} could not be loaded", typeName));
         }
      };

      if (typeName == "LedWizEquivalent")
         load(new LedWizEquivalent());
      else if (typeName == "AnalogAlphaToy")
         load(new AnalogAlphaToy());
      else if (typeName == "RGBAToy")
         load(new RGBAToy());
      else if (typeName == "LedStrip")
         load(new LedStrip());
      else if (typeName == "Lamp")
         load(new Lamp());
      else if (typeName == "RGBLed")
         load(new RGBLed());
      else if (typeName == "Motor")
         load(new Motor());
      else if (typeName == "GearMotor")
         load(new GearMotor());
      else if (typeName == "Shaker")
         load(new Shaker());
      else if (typeName == "AnalogAlphaToyGroup")
         load(new AnalogAlphaToyGroup());
      else if (typeName == "RGBAToyGroup")
         load(new RGBAToyGroup());
      else
         Log::Warning(StringExtensions::Build("Toy type {0} not found during deserialization of cabinet data.", typeName));
   }

   return true;
}

}
