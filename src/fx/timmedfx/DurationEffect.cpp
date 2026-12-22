#include "DurationEffect.h"
#include "../../table/TableElementData.h"
#include "../../table/Table.h"
#include "../../Pinball.h"
#include "../../pinballsupport/AlarmHandler.h"

namespace DOF
{

DurationEffect::DurationEffect()
   : m_retriggerBehaviour(RetriggerBehaviourEnum::Restart)
   , m_durationMs(500)
   , m_active(false)
   , m_durationEndCallback(this, &DurationEffect::DurationEnd)
{
}

void DurationEffect::Trigger(TableElementData* tableElementData)
{
   if (m_targetEffect != nullptr && tableElementData->m_value != 0)
   {
      if (!m_active)
      {
         TriggerTargetEffect(tableElementData);
         m_table->GetPinball()->GetAlarms()->RegisterAlarm(m_durationMs, m_durationEndCallback, *tableElementData);
         m_active = true;
      }
      else if (m_retriggerBehaviour == RetriggerBehaviourEnum::Restart)
         m_table->GetPinball()->GetAlarms()->RegisterAlarm(m_durationMs, m_durationEndCallback, *tableElementData);
   }
}

void DurationEffect::DurationEnd(TableElementData* tableElementData)
{
   tableElementData->m_value = 0;
   TriggerTargetEffect(tableElementData);
   m_active = false;
}

void DurationEffect::Finish()
{
   try
   {
      m_table->GetPinball()->GetAlarms()->UnregisterAlarm(m_durationEndCallback);
   }
   catch (...)
   {
   }
   m_active = false;
   EffectEffectBase::Finish();
}

void DurationEffect::DeserializeFromXml(const tinyxml2::XMLElement* element)
{
   EffectEffectBase::DeserializeFromXml(element);

   int value;
   RetriggerBehaviourEnum retriggerBehaviour;
   if (ReadXmlRetriggerBehaviour(element, "RetriggerBehaviour", retriggerBehaviour))
      SetRetriggerBehaviour(retriggerBehaviour);
   if (ReadXmlInt(element, "DurationMs", value))
      SetDurationMs(value);
}

}