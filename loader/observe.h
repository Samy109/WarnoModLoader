// Signature-free hooks: see WmlContext in wml_api.h and thunk.asm.
#pragma once
#include "../include/wml/wml_api.h"

namespace wml {

bool ObserveFunction(void* target, WmlObserveFn callback, void* user, const char** error);
bool ObserveSlot(void** slot, WmlObserveFn callback, void* user, const char** error);

}  // namespace wml
