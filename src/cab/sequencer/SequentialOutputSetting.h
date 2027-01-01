#pragma once

#include "../../general/generic/IXmlSerializable.h"
#include <cstdint>
#include <string>
#include <vector>

namespace DOF
{

class SequentialOutputDevice : public IXmlSerializable
{
public:
   SequentialOutputDevice();
   virtual ~SequentialOutputDevice() = default;

   const std::string& GetName() const { return m_name; }
   void SetName(const std::string& value) { m_name = value; }

   int GetConfigPostfixID() const { return m_configPostfixID; }
   void SetConfigPostfixID(int value) { m_configPostfixID = value; }

   const std::string& GetOutputs() const { return m_outputs; }
   void SetOutputs(const std::string& value);

   const std::vector<int>& GetOutputList() const { return m_outputList; }

   int GetOutputMaxTime() const { return m_outputMaxTime; }
   void SetOutputMaxTime(int value) { m_outputMaxTime = value; }

   int64_t GetOutputTimestamp() const { return m_outputTimestamp; }
   void SetOutputTimestamp(int64_t value) { m_outputTimestamp = value; }

   int GetOutputIndex() const { return m_outputIndex; }
   void SetOutputIndex(int value) { m_outputIndex = value; }

   int GetSetNextOutputValue();

   virtual tinyxml2::XMLElement* ToXml(tinyxml2::XMLDocument& doc) const override;
   virtual bool FromXml(const tinyxml2::XMLElement* element) override;
   virtual std::string GetXmlElementName() const override { return "SequentialOutputDevice"; }

private:
   std::string m_name;
   int m_configPostfixID;
   std::string m_outputs;
   std::vector<int> m_outputList;
   int m_outputMaxTime;
   int64_t m_outputTimestamp;
   int m_outputIndex;
};

class SequentialOutputSetting : public IXmlSerializable
{
public:
   SequentialOutputSetting();
   virtual ~SequentialOutputSetting();

   const std::string& GetName() const { return m_name; }
   void SetName(const std::string& value) { m_name = value; }

   bool IsEnabled() const { return m_enabled; }
   void SetEnabled(bool value) { m_enabled = value; }

   const std::vector<SequentialOutputDevice*>& GetSequentialOutputDeviceList() const { return m_sequentialOutputDeviceList; }

   virtual tinyxml2::XMLElement* ToXml(tinyxml2::XMLDocument& doc) const override;
   virtual bool FromXml(const tinyxml2::XMLElement* element) override;
   virtual std::string GetXmlElementName() const override { return "SequentialOutputSetting"; }

private:
   void ClearDevices();

   std::string m_name;
   bool m_enabled;
   std::vector<SequentialOutputDevice*> m_sequentialOutputDeviceList;
};

}
