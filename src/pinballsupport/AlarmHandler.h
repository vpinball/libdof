#pragma once

#include "DOF/DOF.h"
#include "Action.h"
#include "../table/TableElementData.h"
#include <functional>
#include <vector>
#include <mutex>
#include <chrono>
#include <memory>
#include <cstdint>

namespace DOF
{

class Cabinet;
class Pinball;

class AlarmHandler
{
public:
   using AlarmCallback = Action;
   using TimePoint = std::chrono::steady_clock::time_point;

   AlarmHandler();
   ~AlarmHandler();

   void Init(Pinball* pPinball);
   void Finish();

   void RegisterAlarm(int durationMs, AlarmCallback alarmHandler, bool doNotUnregister = false);
   void UnregisterAlarm(AlarmCallback alarmHandler);
   void RegisterAlarm(int durationMs, AlarmCallback alarmHandler, const TableElementData& parameter, bool doNotUnregister = false);

   void RegisterIntervalAlarm(int intervalMs, AlarmCallback intervalAlarmHandler);
   void UnregisterIntervalAlarm(AlarmCallback intervalAlarmHandler);
   TimePoint GetNextAlarmTime();
   bool ExecuteAlarms(TimePoint alarmTime);

private:
   struct AlarmSetting
   {
      TimePoint alarmTime;
      AlarmCallback alarmHandler;
      TableElementData parameter;
      bool hasParameter;

      AlarmSetting(TimePoint time, AlarmCallback handler)
         : alarmTime(time)
         , alarmHandler(handler)
         , hasParameter(false)
      {
      }

      AlarmSetting(TimePoint time, AlarmCallback handler, const TableElementData& param)
         : alarmTime(time)
         , alarmHandler(handler)
         , parameter(param)
         , hasParameter(true)
      {
      }

      void Execute()
      {
         if (hasParameter)
            alarmHandler(&parameter);
         else
            alarmHandler();
      }
   };

   struct IntervalAlarmSetting
   {
      int intervalMs;
      TimePoint nextAlarm;
      AlarmCallback intervalAlarmHandler;
      uint64_t id;

      IntervalAlarmSetting(int interval, AlarmCallback handler, uint64_t registration)
         : intervalMs(interval)
         , intervalAlarmHandler(handler)
         , nextAlarm(std::chrono::steady_clock::now() + std::chrono::milliseconds(interval))
         , id(registration)
      {
      }
   };

   std::recursive_mutex m_alarmMutex;
   std::recursive_mutex m_intervalAlarmMutex;
   std::vector<AlarmSetting> m_alarmList;
   std::vector<IntervalAlarmSetting> m_intervalAlarmList;
   uint64_t m_nextIntervalAlarmId = 1;

   TimePoint GetNextAlarm();
   TimePoint GetNextIntervalAlarm();
   bool ProcessAlarms(TimePoint alarmTime);
   bool ProcessIntervalAlarms(TimePoint alarmTime);
};

}