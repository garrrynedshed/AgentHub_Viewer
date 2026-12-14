// Hides API keys and passwords in text the viewer reads itself. The list is ../secret-rules.inc, shared with the watcher.
#pragma once
#include <string>

// Text that can't be checked is replaced, never returned as it was.
std::string hideSecrets(const std::string& text);
