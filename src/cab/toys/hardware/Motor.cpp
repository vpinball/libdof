#include "Motor.h"
#include "DOF/Config.h"
#include "../../Cabinet.h"
#include "../../../pinballsupport/AlarmHandler.h"
#include "../../out/IOutput.h"
#include "../../../Log.h"
#include "../../../general/MathExtensions.h"
#include "../../../general/StringExtensions.h"
#include <algorithm>
#include <functional>
#include <stdexcept>

namespace DOF
{

Motor::Motor()
   : m_maxRunTimeMs(300000)
   , m_kickstartPower(255)
   , m_kickstartDurationMs(100)
   , m_minPower(1)
   , m_maxPower(255)
   , m_currentMotorPower(0)
   , m_targetMotorPower(0)
   , m_kickstartActive(false)
   , m_turnedOffAfterMaxRunTime(false)
   , m_alarmHandler(nullptr)
{
}

Motor::~Motor() { }

void Motor::Init(Cabinet* cabinet)
{
   AnalogAlphaToy::Init(cabinet);

   if (cabinet != nullptr)
   {
      m_alarmHandler = cabinet->GetAlarms();
   }
}

void Motor::Finish()
{
   if (m_alarmHandler != nullptr)
   {
      m_alarmHandler->UnregisterAlarm(Action(this, &Motor::KickStartEnd));
      m_alarmHandler->UnregisterAlarm(Action(this, &Motor::MaxRunTimeMotorStop));
      m_alarmHandler = nullptr;
   }

   AnalogAlphaToy::Finish();
}

void Motor::UpdateOutputs()
{
   IOutput* output = GetOutput();
   if (output == nullptr)
      return;

   int p = m_fadingCurve.MapValue(MathExtensions::Limit(GetResultingValue(), 0, 255));

   if (p != 0)
   {
      int powerRange = (m_maxPower >= m_minPower) ? (m_maxPower - m_minPower) : (m_minPower - m_maxPower);
      p = MathExtensions::Limit(static_cast<int>(static_cast<double>(powerRange) / 255 * p) + m_minPower, m_minPower, m_maxPower);
   }

   if (p == 0)
      m_turnedOffAfterMaxRunTime = false;

   if (!m_turnedOffAfterMaxRunTime)
   {
      if (m_currentMotorPower == 0)
      {
         if (p > 0)
         {
            if (m_kickstartDurationMs > 0 && m_kickstartPower > 0 && p <= m_kickstartPower)
            {
               m_targetMotorPower = p;

               if (!m_kickstartActive)
               {
                  m_currentMotorPower = m_kickstartPower;
                  output->SetOutput(static_cast<uint8_t>(m_currentMotorPower));
                  m_kickstartActive = true;

                  if (m_alarmHandler != nullptr)
                  {
                     m_alarmHandler->RegisterAlarm(m_kickstartDurationMs, Action(this, &Motor::KickStartEnd));
                  }
               }
            }
            else
            {
               m_currentMotorPower = p;
               m_targetMotorPower = p;
               output->SetOutput(static_cast<uint8_t>(p));
               m_kickstartActive = false;
            }

            if (m_maxRunTimeMs > 0 && m_alarmHandler != nullptr)
            {
               m_alarmHandler->RegisterAlarm(m_maxRunTimeMs, Action(this, &Motor::MaxRunTimeMotorStop));
            }
         }
      }
      else if (m_kickstartActive)
      {
         if (p > 0)
         {
            m_targetMotorPower = p;
         }
         else
         {
            if (m_alarmHandler != nullptr)
            {
               m_alarmHandler->UnregisterAlarm(Action(this, &Motor::KickStartEnd));
               m_alarmHandler->UnregisterAlarm(Action(this, &Motor::MaxRunTimeMotorStop));
            }
            m_targetMotorPower = 0;
            m_currentMotorPower = 0;
            output->SetOutput(0);
         }
      }
      else
      {
         if (p == 0)
         {
            if (m_alarmHandler != nullptr)
            {
               m_alarmHandler->UnregisterAlarm(Action(this, &Motor::KickStartEnd));
               m_alarmHandler->UnregisterAlarm(Action(this, &Motor::MaxRunTimeMotorStop));
            }
            m_targetMotorPower = 0;
            m_currentMotorPower = 0;
            output->SetOutput(0);
         }
         else if (p != m_currentMotorPower)
         {
            m_currentMotorPower = p;
            m_targetMotorPower = p;
            output->SetOutput(static_cast<uint8_t>(p));
         }
      }
   }
}

void Motor::MaxRunTimeMotorStop()
{
   if (m_alarmHandler != nullptr)
   {
      m_alarmHandler->UnregisterAlarm(Action(this, &Motor::KickStartEnd));
   }

   m_kickstartActive = false;
   m_currentMotorPower = 0;
   m_targetMotorPower = 0;
   m_turnedOffAfterMaxRunTime = true;

   IOutput* output = GetOutput();
   if (output != nullptr)
   {
      output->SetOutput(0);
   }
}

void Motor::KickStartEnd()
{
   m_kickstartActive = false;
   m_currentMotorPower = m_targetMotorPower;

   IOutput* output = GetOutput();
   if (output != nullptr)
   {
      output->SetOutput(static_cast<uint8_t>(m_currentMotorPower));
   }
}

void Motor::SetMaxRunTimeMs(int value) { m_maxRunTimeMs = MathExtensions::Limit(value, 0, INT_MAX); }

void Motor::SetKickstartPower(int value) { m_kickstartPower = MathExtensions::Limit(value, 0, 255); }

void Motor::SetKickstartDurationMs(int value) { m_kickstartDurationMs = MathExtensions::Limit(value, 0, 5000); }

void Motor::SetMinPower(int value) { m_minPower = MathExtensions::Limit(value, 0, 255); }

void Motor::SetMaxPower(int value) { m_maxPower = MathExtensions::Limit(value, 0, 255); }

bool Motor::FromXml(const tinyxml2::XMLElement* element)
{
   if (!AnalogAlphaToy::FromXml(element))
      return false;

   bool strict = Config::GetInstance()->IsStrictSetup();
   bool loaded = true;
   auto loadElement = [&](const char* name, auto setter)
   {
      const tinyxml2::XMLElement* elem = element->FirstChildElement(name);
      if (elem && elem->GetText())
      {
         try
         {
            setter(elem->GetText());
         }
         catch (...)
         {
            Log::Warning(StringExtensions::Build("The value {0} is not valid for {1} of {2}.", elem->GetText(), name, GetName()));
            if (strict)
               loaded = false;
         }
      }
   };
   auto toInt = [strict](const char* text)
   {
      size_t end = 0;
      int value = std::stoi(text, &end);
      if (strict && !StringExtensions::IsNullOrWhiteSpace(text + end))
         throw std::invalid_argument(text);
      return value;
   };

   loadElement("MaxRunTimeMs", [&](const char* text) { SetMaxRunTimeMs(toInt(text)); });
   loadElement("KickstartPower", [&](const char* text) { SetKickstartPower(toInt(text)); });
   loadElement("KickstartDurationMs", [&](const char* text) { SetKickstartDurationMs(toInt(text)); });
   loadElement("MinPower", [&](const char* text) { SetMinPower(toInt(text)); });
   loadElement("MaxPower", [&](const char* text) { SetMaxPower(toInt(text)); });

   return loaded;
}

}
