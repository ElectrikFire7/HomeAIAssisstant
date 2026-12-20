#pragma once

#include "MethodTrigger.h"

#ifndef HOMEBOT_MAX_TRIGGERS
#define HOMEBOT_MAX_TRIGGERS 8
#endif

namespace homebot {

// Finds the registered MethodTrigger for a key.
class Dispatcher {
 public:
  // False if the key is empty or already taken, or there is no room.
  bool add(MethodTrigger& trigger) {
    const char* key = trigger.key();
    if (!key || !*key || find(key) || count_ == HOMEBOT_MAX_TRIGGERS) return false;
    triggers_[count_++] = &trigger;
    return true;
  }

  MethodTrigger* find(const char* key) const {
    for (size_t i = 0; i < count_; i++) {
      if (strcmp(triggers_[i]->key(), key) == 0) return triggers_[i];
    }
    return nullptr;
  }

 private:
  MethodTrigger* triggers_[HOMEBOT_MAX_TRIGGERS] = {};
  size_t count_ = 0;
};

}  // namespace homebot
