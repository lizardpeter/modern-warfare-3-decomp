// sources: vk_resources_engine.cpp
// test_resources.cpp again under the validation layer's synchronization checks: every copy, read and draw waits for the
// writes it needs, which a software driver would do in order anyway.
#define SYNCHRONIZATION
#include "test_resources.cpp"
