#include "Pinball.h"

#include <exception>
#include <filesystem>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>

#include "DOF/Config.h"
#include "Log.h"
#include "Logger.h"
#include "cab/Cabinet.h"
#include "cab/CabinetConfigException.h"
#include "cab/ICabinetOwner.h"
#include "cab/CabinetOwner.h"
#include "cab/out/OutputControllerList.h"
#include "cab/overrides/TableOverrideSettings.h"
#include "cab/schedules/ScheduledSettings.h"
#include "cab/sequencer/SequentialOutputSettings.h"
#include "cab/toys/ToyList.h"
#include "globalconfiguration/GlobalConfig.h"
#include "pinballsupport/AlarmHandler.h"
#include "pinballsupport/InputQueue.h"
#include "table/Table.h"
#include "table/TableElementData.h"
#include "ledcontrol/loader/LedControlConfigList.h"
#include "ledcontrol/loader/LedControlConfig.h"
#include "ledcontrol/setup/Configurator.h"
#include "general/FileInfo.h"
#include "general/Path.h"
#include "general/StringExtensions.h"

namespace DOF
{

namespace
{

std::atomic<bool> s_strictSetup { false };

std::string GetInnermostCause(const std::exception& e, int* line = nullptr, bool* unreadable = nullptr)
{
   const CabinetConfigException* configException = dynamic_cast<const CabinetConfigException*>(&e);
   if (configException && configException->GetLine() > 0 && line)
      *line = configException->GetLine();
   if (configException && configException->IsUnreadable() && unreadable)
      *unreadable = true;

   try
   {
      std::rethrow_if_nested(e);
   }
   catch (const std::exception& inner)
   {
      return GetInnermostCause(inner, line, unreadable);
   }
   return e.what();
}

void LogCabinetConfigError(const std::string& filename, const std::exception& e)
{
   int line = 0;
   bool unreadable = false;
   std::string reason = GetInnermostCause(e, &line, &unreadable);
   if (reason.length() > 200)
      reason = reason.substr(0, 200) + "...";

   std::error_code errorCode;
   bool isEmpty = std::filesystem::file_size(filename, errorCode) == 0 && !errorCode;

   Log::Warning(StringExtensions::Build("The cabinet config file could not be loaded: {0}", filename));
   Log::Warning("The controllers and toys set up in this file will not work. DOF only uses the devices it can detect by itself.");
   if (unreadable)
   {
      Log::Warning(StringExtensions::Build("What is wrong: the file can't be read. {0}", reason));
      Log::Warning("How to fix it: close other programs that use the file, check that your user is allowed to read it, and start the table again.");
   }
   else if (isEmpty)
   {
      Log::Warning("What is wrong: the file is empty.");
      Log::Warning("How to fix it: put back a copy of the file or create it again, and start the table again.");
   }
   else if (line > 0)
   {
      Log::Warning(StringExtensions::Build("What is wrong: there is a mistake in the file at or just before line {0}. {1}", std::to_string(line), reason));
      Log::Warning("How to fix it: open the file in a text editor, correct the mistake around that line, save the file and start the table again.");
   }
   else
   {
      Log::Warning(StringExtensions::Build("What is wrong: {0}", reason));
      Log::Warning("How to fix it: open the file in a text editor, correct the mistake, save the file and start the table again.");
   }
}

}

void Config::SetStrictSetup(bool strictSetup) { s_strictSetup = strictSetup; }

bool Config::IsStrictSetup() const { return s_strictSetup; }

Pinball::Pinball()
   : m_table(new Table())
   , m_cabinet(new Cabinet())
   , m_alarms(new AlarmHandler())
   , m_globalConfig(new GlobalConfig())
   , m_inputQueue(new InputQueue())
   , m_keepMainThreadAlive(false)
   , m_mainThreadDoWork(false)
   , m_cabinetOwner(nullptr)
{
}

Pinball::~Pinball()
{
   delete m_table;
   delete m_cabinet;
   delete m_alarms;
   delete m_globalConfig;
   delete m_inputQueue;
   delete m_cabinetOwner;
}

void Pinball::Setup(const std::string& globalConfigFileName, const std::string& tableFilename, const std::string& romName)
{
   bool globalConfigLoaded = true;

   ScheduledSettings::GetInstance().Clear();
   TableOverrideSettings::GetInstance()->ClearSettings();
   SequentialOutputSettings::GetInstance().Clear();

   try
   {
      Log::Write(StringExtensions::Build("Global config filename is \"{0}\"", globalConfigFileName));
      if (!globalConfigFileName.empty())
      {
         FileInfo* globalConfigFile = new FileInfo(globalConfigFileName);
         GlobalConfig* newGlobalConfig = GlobalConfig::GetGlobalConfigFromConfigXmlFile(globalConfigFile->FullName());
         if (!newGlobalConfig)
         {
            if (Config::GetInstance()->IsStrictSetup())
            {
               delete globalConfigFile;
               throw std::runtime_error("the global config " + globalConfigFileName + " could not be loaded");
            }
            Log::Write("No global config file loaded");
            globalConfigLoaded = false;

            newGlobalConfig = new GlobalConfig();
         }
         delete m_globalConfig;
         m_globalConfig = newGlobalConfig;
         m_globalConfig->SetGlobalConfigFilename(globalConfigFileName);
         delete globalConfigFile;
      }
      else
      {
         if (Config::GetInstance()->IsStrictSetup())
            throw std::runtime_error("no global config was given");
         delete m_globalConfig;
         m_globalConfig = new GlobalConfig();
         m_globalConfig->SetGlobalConfigFilename(globalConfigFileName);
      }
   }
   catch (const std::exception& e)
   {
      throw std::runtime_error(std::string("DirectOutput framework could not initialize global config.\n Inner exception: ") + e.what());
   }

   try
   {
      Log::SetFilename(m_globalConfig->GetLogFilename(!StringExtensions::IsNullOrWhiteSpace(tableFilename) ? FileInfo(tableFilename).FullName() : "", romName));
      Log::SetInstrumentations(m_globalConfig->GetInstrumentation());

      if (m_globalConfig->IsEnableLogging() && m_globalConfig->IsClearLogOnSessionStart())
      {
         try
         {
            FileInfo* logFile = new FileInfo(m_globalConfig->GetLogFilename(!StringExtensions::IsNullOrWhiteSpace(tableFilename) ? FileInfo(tableFilename).FullName() : "", romName));
            if (logFile->Exists())
               logFile->Delete();
            delete logFile;
         }
         catch (const std::exception& e)
         {
         }
      }

      Log::Init(m_globalConfig->IsEnableLogging());
   }
   catch (const std::exception& e)
   {
      throw std::runtime_error(std::string("DirectOutput framework could not initialize the log file.\n Inner exception: ") + e.what());
   }

   Log::AfterInit();

   try
   {
      if (globalConfigLoaded)
      {
         Log::Write(StringExtensions::Build("Global config file loaded from: {0}", globalConfigFileName));
      }
      else
      {
         if (!StringExtensions::IsNullOrWhiteSpace(globalConfigFileName))
         {
            Log::Write(StringExtensions::Build("Could not find or load the global config file {0}", globalConfigFileName));
         }
         else
         {
            Log::Write("No GlobalConfig file loaded. Using newly instanciated GlobalConfig object instead.");
         }
      }

      Log::Write("Loading Pinball parts");

      Log::Write("Loading cabinet");

      delete m_cabinet;
      m_cabinet = nullptr;
      FileInfo* cabinetConfigFile = m_globalConfig->GetCabinetConfigFile();
      if (cabinetConfigFile != nullptr)
      {
         if (cabinetConfigFile->Exists())
         {
            Log::Write(StringExtensions::Build("Will load cabinet config file: {0}", cabinetConfigFile->FullName()));
            try
            {
               m_cabinet = Cabinet::GetCabinetFromConfigXmlFile(cabinetConfigFile);

               Log::Write(StringExtensions::Build("{0} output controller definitions and {1} toy definitions loaded from cabinet config.",
                  std::to_string(static_cast<int>(m_cabinet->GetOutputControllers()->size())), std::to_string(static_cast<int>(m_cabinet->GetToys()->size()))));

               m_cabinet->SetCabinetConfigurationFilename(cabinetConfigFile->FullName());
               if (m_cabinet->IsAutoConfigEnabled())
               {
                  Log::Write("Cabinet config file has AutoConfig feature enabled. Calling AutoConfig.");
                  try
                  {
                     m_cabinet->AutoConfig();
                  }
                  catch (const std::exception& e)
                  {
                     Log::Exception(StringExtensions::Build("An exception occured during cabinet auto configuration: {0}", e.what()));
                  }
                  Log::Write("Autoconfig complete.");
               }
               Log::Write(StringExtensions::Build("Cabinet config loaded successfully from {0}", cabinetConfigFile->FullName()));
            }
            catch (const std::exception& e)
            {
               if (Config::GetInstance()->IsStrictSetup())
               {
                  delete m_cabinet;
                  m_cabinet = nullptr;
                  std::string name = cabinetConfigFile->FullName();
                  delete cabinetConfigFile;
                  throw std::runtime_error(StringExtensions::Build("the cabinet config {0} could not be loaded: {1}", name, GetInnermostCause(e)));
               }
               LogCabinetConfigError(cabinetConfigFile->FullName(), e);
            }
         }
         else
         {
            Log::Warning(StringExtensions::Build("Cabinet config file {0} does not exist.", cabinetConfigFile->FullName()));
            if (Config::GetInstance()->IsStrictSetup())
            {
               std::string name = cabinetConfigFile->FullName();
               delete cabinetConfigFile;
               throw std::runtime_error(StringExtensions::Build("the cabinet config {0} does not exist", name));
            }
         }
         delete cabinetConfigFile;
      }
      else if (Config::GetInstance()->IsStrictSetup() && !StringExtensions::IsNullOrWhiteSpace(m_globalConfig->GetCabinetConfigFilePattern().GetPattern()))
      {
         std::string pattern = m_globalConfig->GetCabinetConfigFilePattern().GetPattern();
         Log::Warning(StringExtensions::Build("No cabinet config file matches {0}.", pattern));
         throw std::runtime_error(StringExtensions::Build("the cabinet config {0} does not exist", pattern));
      }
      if (m_cabinet == nullptr)
      {
         Log::Write("No cabinet config file loaded. Will use AutoConfig.");

         m_cabinet = new Cabinet();
         m_cabinet->AutoConfig();
      }

      Log::Write("Cabinet loaded");

      Log::Write("Loading table config");

      delete m_table;
      m_table = new Table();
      m_table->SetAddLedControlConfig(true);

      if (!StringExtensions::IsNullOrWhiteSpace(tableFilename))
      {
         FileInfo* tableFile = new FileInfo(tableFilename);
         FileInfo* tableConfigFile = m_globalConfig->GetTableConfigFile(tableFile->FullName());
         if (tableConfigFile != nullptr)
         {
            Log::Write(StringExtensions::Build("Will load table config from {0}", tableConfigFile->FullName()));
            try
            {
               Table* newTable = Table::GetTableFromConfigXmlFile(tableConfigFile->FullName());
               if (!newTable)
                  throw std::runtime_error(StringExtensions::Build("{0} is not a valid table config", tableConfigFile->FullName()));
               delete m_table;
               m_table = newTable;
               m_table->SetTableConfigurationFilename(tableConfigFile->FullName());
               Log::Write(StringExtensions::Build("Table config loaded successfully from {0}", tableConfigFile->FullName()));
            }
            catch (const std::exception& e)
            {
               Log::Exception(StringExtensions::Build("A exception occurred when loading table config: {0} - {1}", tableConfigFile->FullName(), e.what()));
            }
            if (m_table->IsAddLedControlConfig())
            {
               Log::Write("Table config allows mix with ledcontrol configs.");
            }
         }
         else
         {
            Log::Warning("No table config file found. Will try to load config from LedControl file(s).");
         }
         delete tableConfigFile;
         delete tableFile;
      }
      else
      {
         Log::Write("No TableFilename specified, will use empty tableconfig");
      }
      if (m_table->IsAddLedControlConfig())
      {
         if (!StringExtensions::IsNullOrWhiteSpace(romName))
         {
            Log::Write(StringExtensions::Build("Will try to load configs from DirectOutput.ini or LedControl.ini file(s) for RomName {0}", romName));

            std::unordered_map<int, FileInfo> ledControlIniFiles = m_globalConfig->GetIniFilesDictionary(tableFilename);

            LedControlConfigList* l = new LedControlConfigList();
            if (ledControlIniFiles.size() > 0)
            {
               l->LoadLedControlFiles(ledControlIniFiles, false);
               Log::Write(StringExtensions::Build("{0} directoutputconfig.ini or ledcontrol.ini files loaded.", std::to_string(ledControlIniFiles.size())));
            }
            else
            {
               Log::Write("No directoutputconfig.ini or ledcontrol.ini files found.");
            }

            if (!l->ContainsConfig(romName))
            {
               Log::Write(StringExtensions::Build("No config for table found in LedControl data for RomName {0}.", romName));
            }
            else
            {
               Log::Write(StringExtensions::Build("Config for RomName {0} exists in LedControl data. Updating cabinet and config.", romName));

               Configurator* c = new Configurator();
               c->SetEffectMinDurationMs(m_globalConfig->GetLedControlMinimumEffectDurationMs());
               c->SetEffectRGBMinDurationMs(m_globalConfig->GetLedControlMinimumRGBEffectDurationMs());
               c->Setup(l, m_table, m_cabinet, romName);
               delete c;
            }
            delete l;
         }
         else
         {
            Log::Write("Cant load config from directoutput.ini or ledcontrol.ini file(s) since no RomName was supplied. No ledcontrol config will be loaded.");
         }
      }
      if (StringExtensions::IsNullOrWhiteSpace(m_table->GetTableName()))
      {
         if (!StringExtensions::IsNullOrWhiteSpace(tableFilename))
            m_table->SetTableName(Path::GetFileNameWithoutExtension(FileInfo(tableFilename).FullName()));
         else if (!StringExtensions::IsNullOrWhiteSpace(romName))
            m_table->SetTableName(romName);
      }
      if (!StringExtensions::IsNullOrWhiteSpace(tableFilename))
         m_table->SetTableFilename(FileInfo(tableFilename).FullName());
      if (!StringExtensions::IsNullOrWhiteSpace(romName))
         m_table->SetRomName(romName);
      Log::Write(StringExtensions::Build("Table config loading finished: romname={0}, tablename={1}", romName, m_table->GetTableName()));

      TableOverrideSettings::GetInstance()->SetActiveRomName(romName);
      TableOverrideSettings::GetInstance()->SetActiveTableName(m_table->GetTableName());
      TableOverrideSettings::GetInstance()->ActivateOverrides();

      Log::Write("Pinball parts loaded");
   }
   catch (const std::exception& e)
   {
      Log::Exception(StringExtensions::Build("DirectOutput framework has encountered an exception during setup: {0}", e.what()));
      throw std::runtime_error(std::string("DirectOutput framework has encountered a exception during setup.\n Inner exception: ") + e.what());
   }
}

void Pinball::Init()
{
   try
   {
      Log::Write("Starting processes");

      delete m_cabinetOwner;
      m_cabinetOwner = new CabinetOwner();
      m_cabinetOwner->SetAlarms(m_alarms);
      m_cabinetOwner->GetConfigurationSettings().emplace("LedControlMinimumEffectDurationMs", std::to_string(m_globalConfig->GetLedControlMinimumEffectDurationMs()));
      m_cabinetOwner->GetConfigurationSettings().emplace("LedWizDefaultMinCommandIntervalMs", std::to_string(m_globalConfig->GetLedWizDefaultMinCommandIntervalMs()));
      m_cabinetOwner->GetConfigurationSettings().emplace("PacLedDefaultMinCommandIntervalMs", std::to_string(m_globalConfig->GetPacLedDefaultMinCommandIntervalMs()));
      m_cabinet->Init(m_cabinetOwner);

      m_tableStarted = true;
      m_table->Init(this);
      m_alarmsStarted = true;
      m_alarms->Init(this);
      m_table->TriggerStaticEffects();
      m_cabinet->Update();

      InitMainThread();
      Log::Write("Framework initialized.");
      Log::Write("Have fun! :)");
   }
   catch (const std::exception& e)
   {
      Log::Exception(StringExtensions::Build("DirectOutput framework has encountered an exception during initialization: {0}", e.what()));
      throw std::runtime_error(std::string("DirectOutput framework has encountered a exception during initialization.\n Inner exception: ") + e.what());
   }
}

void Pinball::Finish()
{
   Log::Write("Finishing framework");
   std::string errors;
   bool failed = false;
   auto step = [&errors, &failed](const char* name, const std::function<void()>& action)
   {
      std::string error;
      try
      {
         action();
         return;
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
      Log::Exception(StringExtensions::Build("An exception occured while finishing the {0}: {1}", name, error));
      errors += (errors.empty() ? "" : "; ") + StringExtensions::Build("{0}: {1}", name, error);
   };
   step("main thread", [this]() { FinishMainThread(); });
   if (m_alarmsStarted && m_alarms)
      step("alarms", [this]() { m_alarms->Finish(); });
   if (m_tableStarted && m_table)
      step("table", [this]() { m_table->Finish(); });
   if (m_cabinet)
      step("cabinet", [this]() { m_cabinet->Finish(); });
   m_alarmsStarted = m_tableStarted = false;
   if (m_cabinet)
      m_cabinet->SetOwner(nullptr);
   delete m_cabinetOwner;
   m_cabinetOwner = nullptr;
   if (failed)
      throw std::runtime_error("DirectOutput framework has encountered while finishing.\n Inner exception: " + errors);

   Log::Write("DirectOutput framework finished.");
   Log::Write("Bye and thanks for using!");
}

void Pinball::InitMainThread()
{
   if (!IsMainThreadActive())
   {
      m_keepMainThreadAlive = true;
      try
      {
         m_mainThread = std::thread(&Pinball::MainThreadDoIt, this);
      }
      catch (const std::exception& e)
      {
         Log::Exception(StringExtensions::Build("DirectOutput MainThread could not start: {0}", e.what()));
         throw std::runtime_error("DirectOutput MainThread could not start.");
      }
   }
}

void Pinball::FinishMainThread()
{
   if (m_mainThread.joinable())
   {
      try
      {
         m_keepMainThreadAlive = false;
         m_mainThreadCV.notify_one();

         if (m_mainThread.joinable())
         {
            m_mainThread.join();
         }
      }
      catch (const std::exception& e)
      {
         Log::Exception(StringExtensions::Build("An error occured during termination of DirectOutput MainThread: {0}", e.what()));
         throw std::runtime_error("An error occured during termination of DirectOutput MainThread");
      }
   }
}

void Pinball::MainThreadSignal()
{
   std::lock_guard<std::mutex> lock(m_mainThreadMutex);
   m_mainThreadDoWork = true;
   m_mainThreadCV.notify_one();
}

void Pinball::MainThreadDoIt()
{
   try
   {
      while (m_keepMainThreadAlive)
      {
         bool updateRequired = false;
         auto start = std::chrono::steady_clock::now();

         while (m_inputQueue->Count() > 0 && std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count() <= MAX_INPUT_DATA_PROCESSING_TIME_MS
            && m_keepMainThreadAlive)
         {
            try
            {
               TableElementData data = m_inputQueue->Dequeue();
               m_table->UpdateTableElement(&data);
               updateRequired = true;
            }
            catch (const std::exception& e)
            {
               Log::Exception(StringExtensions::Build("An unhandled exception occured while processing table element data: {0}", e.what()));
            }
         }

         if (m_keepMainThreadAlive)
         {
            try
            {
               auto now = std::chrono::steady_clock::now();
               updateRequired |= m_alarms->ExecuteAlarms(now + std::chrono::milliseconds(1));
            }
            catch (const std::exception& e)
            {
               Log::Exception(StringExtensions::Build("An unhandled exception occured while executing timer events: {0}", e.what()));
            }
         }

         if (updateRequired && m_keepMainThreadAlive)
         {
            try
            {
               m_cabinet->Update();
            }
            catch (const std::exception& e)
            {
               Log::Exception(StringExtensions::Build("An unhandled exception occured while updating the output controllers: {0}", e.what()));
            }
         }

         if (m_keepMainThreadAlive)
         {
            auto nextAlarm = m_alarms->GetNextAlarmTime();
            auto now = std::chrono::steady_clock::now();

            std::unique_lock<std::mutex> lock(m_mainThreadMutex);

            while (m_inputQueue->Count() == 0 && nextAlarm > now && !m_mainThreadDoWork && m_keepMainThreadAlive)
            {
               long timeoutMs = std::chrono::duration_cast<std::chrono::milliseconds>(nextAlarm - now).count();
               timeoutMs = std::max(1L, std::min(timeoutMs, 50L));

               m_mainThreadCV.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this]() { return m_inputQueue->Count() > 0 || m_mainThreadDoWork || !m_keepMainThreadAlive; });

               now = std::chrono::steady_clock::now();
               nextAlarm = m_alarms->GetNextAlarmTime();
            }
            m_mainThreadDoWork = false;
         }
      }
   }
   catch (const std::exception& e)
   {
      Log::Exception(StringExtensions::Build("An unexpected exception occured in the DirectOutput MainThread: {0}", e.what()));
   }
}

void Pinball::ReceiveData(char type, int number, int value)
{
   m_inputQueue->Enqueue(type, number, value);
   MainThreadSignal();
}

void Pinball::ReceiveData(const std::string& tableElementName, int value)
{
   m_inputQueue->Enqueue(tableElementName, value);
   MainThreadSignal();
}

void Pinball::ReceiveData(const TableElementData& tableElementData)
{
   m_inputQueue->Enqueue(tableElementData);
   MainThreadSignal();
}

}
