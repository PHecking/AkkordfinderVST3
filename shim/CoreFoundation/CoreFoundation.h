// Minimale eigene Deklarationen (oeffentliche ABI), damit ohne Xcode-SDK gebaut werden kann.
// Beim Bauen auf einem Mac wird stattdessen das echte SDK verwendet.
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
extern "C" {
typedef const void* CFTypeRef;
typedef long CFIndex;
typedef const struct __CFAllocator* CFAllocatorRef;
typedef const struct __CFString* CFStringRef;
typedef struct __CFString* CFMutableStringRef;
typedef const struct __CFUUID* CFUUIDRef;
typedef const struct __CFURL* CFURLRef;
typedef const struct __CFLocale* CFLocaleRef;
typedef const struct __CFDictionary* CFDictionaryRef;
typedef struct __CFDictionary* CFMutableDictionaryRef;
typedef const struct __CFArray* CFArrayRef;
typedef const struct __CFData* CFDataRef;
typedef const struct __CFNumber* CFNumberRef;
typedef CFTypeRef CFPropertyListRef;
typedef unsigned long CFTypeID;
typedef CFIndex CFNumberType;
struct CFDictionaryKeyCallBacks { CFIndex version; const void *retain, *release, *copyDescription, *equal, *hash; };
struct CFDictionaryValueCallBacks { CFIndex version; const void *retain, *release, *copyDescription, *equal; };
struct CFArrayCallBacks { CFIndex version; const void *retain, *release, *copyDescription, *equal; };
typedef struct __CFBundle* CFBundleRef;
typedef unsigned long CFOptionFlags;
typedef unsigned char Boolean;
typedef uint8_t UInt8;
typedef uint16_t UniChar;
typedef uint32_t UInt32;
typedef int32_t SInt32;
typedef uint32_t CFStringEncoding;
typedef CFIndex CFComparisonResult;
typedef CFOptionFlags CFStringCompareFlags;
typedef CFIndex CFStringNormalizationForm;
struct CFRange { CFIndex location, length; };
struct CFUUIDBytes { UInt8 byte0, byte1, byte2, byte3, byte4, byte5, byte6, byte7, byte8, byte9, byte10, byte11, byte12, byte13, byte14, byte15; };
enum : CFIndex { kCFCompareLessThan = -1, kCFCompareEqualTo = 0, kCFCompareGreaterThan = 1 };
enum : CFOptionFlags { kCFCompareCaseInsensitive = 1 };
enum : CFIndex { kCFStringNormalizationFormD = 0, kCFStringNormalizationFormKD, kCFStringNormalizationFormC, kCFStringNormalizationFormKC };
enum : CFStringEncoding { kCFStringEncodingMacRoman = 0, kCFStringEncodingWindowsLatin1 = 0x0500, kCFStringEncodingASCII = 0x0600,
	kCFStringEncodingUnicode = 0x0100, kCFStringEncodingUTF16 = 0x0100, kCFStringEncodingUTF8 = 0x08000100,
	kCFStringEncodingMacCentralEurRoman = 29, kCFStringEncodingShiftJIS_X0213_00 = 0x0628 };
extern const CFAllocatorRef kCFAllocatorDefault, kCFAllocatorNull;
extern const CFDictionaryKeyCallBacks kCFTypeDictionaryKeyCallBacks;
extern const CFDictionaryValueCallBacks kCFTypeDictionaryValueCallBacks;
extern const CFArrayCallBacks kCFTypeArrayCallBacks;
enum : CFNumberType { kCFNumberSInt32Type = 3 };
CFTypeID CFGetTypeID (CFTypeRef);
CFTypeID CFDictionaryGetTypeID (void);
CFTypeID CFDataGetTypeID (void);
CFTypeID CFNumberGetTypeID (void);
CFTypeID CFStringGetTypeID (void);
CFMutableDictionaryRef CFDictionaryCreateMutable (CFAllocatorRef, CFIndex, const CFDictionaryKeyCallBacks*, const CFDictionaryValueCallBacks*);
void CFDictionarySetValue (CFMutableDictionaryRef, const void*, const void*);
const void* CFDictionaryGetValue (CFDictionaryRef, const void*);
CFDataRef CFDataCreate (CFAllocatorRef, const UInt8*, CFIndex);
const UInt8* CFDataGetBytePtr (CFDataRef);
CFIndex CFDataGetLength (CFDataRef);
CFNumberRef CFNumberCreate (CFAllocatorRef, CFNumberType, const void*);
Boolean CFNumberGetValue (CFNumberRef, CFNumberType, void*);
CFArrayRef CFArrayCreate (CFAllocatorRef, const void**, CFIndex, const CFArrayCallBacks*);
CFTypeRef CFRetain (CFTypeRef);
void CFRelease (CFTypeRef);
CFUUIDRef CFUUIDCreate (CFAllocatorRef);
CFUUIDBytes CFUUIDGetUUIDBytes (CFUUIDRef);
CFURLRef CFBundleCopyBundleURL (CFBundleRef);
Boolean CFURLGetFileSystemRepresentation (CFURLRef, Boolean, UInt8*, CFIndex);
CFStringRef CFStringCreateWithCString (CFAllocatorRef, const char*, CFStringEncoding);
CFStringRef CFStringCreateWithBytes (CFAllocatorRef, const UInt8*, CFIndex, CFStringEncoding, Boolean);
CFStringRef CFStringCreateWithCharactersNoCopy (CFAllocatorRef, const UniChar*, CFIndex, CFAllocatorRef);
CFStringRef CFStringCreateWithFormat (CFAllocatorRef, CFDictionaryRef, CFStringRef, ...);
CFStringRef CFStringCreateWithFormatAndArguments (CFAllocatorRef, CFDictionaryRef, CFStringRef, va_list);
CFMutableStringRef CFStringCreateMutable (CFAllocatorRef, CFIndex);
CFMutableStringRef CFStringCreateMutableWithExternalCharactersNoCopy (CFAllocatorRef, UniChar*, CFIndex, CFIndex, CFAllocatorRef);
CFIndex CFStringGetLength (CFStringRef);
CFIndex CFStringGetBytes (CFStringRef, CFRange, CFStringEncoding, UInt8, Boolean, UInt8*, CFIndex, CFIndex*);
Boolean CFStringGetCString (CFStringRef, char*, CFIndex, CFStringEncoding);
CFIndex CFStringGetMaximumSizeForEncoding (CFIndex, CFStringEncoding);
double CFStringGetDoubleValue (CFStringRef);
SInt32 CFStringGetIntValue (CFStringRef);
CFComparisonResult CFStringCompare (CFStringRef, CFStringRef, CFStringCompareFlags);
CFComparisonResult CFStringCompareWithOptions (CFStringRef, CFStringRef, CFRange, CFStringCompareFlags);
CFIndex CFStringFindAndReplace (CFMutableStringRef, CFStringRef, CFStringRef, CFRange, CFStringCompareFlags);
void CFStringAppendCharacters (CFMutableStringRef, const UniChar*, CFIndex);
void CFStringAppendCString (CFMutableStringRef, const char*, CFStringEncoding);
void CFStringLowercase (CFMutableStringRef, CFLocaleRef);
void CFStringUppercase (CFMutableStringRef, CFLocaleRef);
void CFStringNormalize (CFMutableStringRef, CFStringNormalizationForm);
}
static inline CFRange CFRangeMake (CFIndex a, CFIndex b) { return {a, b}; }
#ifdef __APPLE__
#define CFSTR(s) ((CFStringRef)__builtin___CFStringMakeConstantString (s))
#else // tests/test_au.cpp laeuft unter Linux mit nachgebildetem CoreFoundation
extern "C" CFStringRef akfTestString (const char*);
#define CFSTR(s) akfTestString (s)
#endif
