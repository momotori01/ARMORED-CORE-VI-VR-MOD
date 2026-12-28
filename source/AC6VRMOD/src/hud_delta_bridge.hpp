#pragma once
#include <reshade.hpp>
#include <cstdint>
namespace ac6::passes::hudtrace {
void whiteBridge(reshade::api::command_list*,uint64_t,uint64_t,uint64_t,unsigned,int,unsigned,unsigned,unsigned,int,unsigned,bool beforeWhite=false);
}
