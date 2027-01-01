#pragma once
// One stored bool, enough for preview.cpp's "ui"/"preview" key.
inline bool storedPreview=false,haveStoredPreview=false,nvsRefuses=false;
struct Preferences {
 bool begin(const char*,bool){return !nvsRefuses;}
 void end(){}
 bool getBool(const char*,bool fallback){return haveStoredPreview?storedPreview:fallback;}
 size_t putBool(const char*,bool v){storedPreview=v;haveStoredPreview=true;return 1;}
};
