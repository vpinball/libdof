#pragma once

#include <string>
#include <utility>
#include <vector>

namespace DOF
{

class VariablesDictionary : public std::vector<std::pair<std::string, std::string>>
{
public:
   VariablesDictionary();
   VariablesDictionary(const std::vector<std::string>& dataToParse);

   std::string& operator[](const std::string& key);
};

}
