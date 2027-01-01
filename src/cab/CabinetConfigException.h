#pragma once

#include <stdexcept>
#include <string>

namespace DOF
{

class CabinetConfigException : public std::runtime_error
{
public:
   CabinetConfigException(const std::string& message, int line = 0, bool unreadable = false)
      : std::runtime_error(message)
      , m_line(line)
      , m_unreadable(unreadable)
   {
   }

   int GetLine() const { return m_line; }
   bool IsUnreadable() const { return m_unreadable; }

private:
   int m_line;
   bool m_unreadable;
};

}
