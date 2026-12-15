#include "Editor.h"
juce::AudioProcessorEditor *Kick::createEditor() { return new Panel(*this); }
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new Kick(); }
