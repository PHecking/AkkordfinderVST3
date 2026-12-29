// Minimale eigene Deklarationen (oeffentliche ABI) fuer die Audio-Unit-Huelle, siehe CoreFoundation.h.
#pragma once
#include <CoreFoundation/CoreFoundation.h>
extern "C" {
typedef int32_t OSStatus;
typedef uint32_t OSType;
typedef int16_t SInt16;
typedef uint64_t UInt64;
typedef float Float32;
typedef double Float64;
typedef struct ComponentInstanceRecord* AudioComponentInstance;
typedef AudioComponentInstance AudioUnit;
typedef UInt32 AudioUnitPropertyID, AudioUnitScope, AudioUnitElement, AudioUnitParameterID, AudioUnitRenderActionFlags;
typedef Float32 AudioUnitParameterValue;
typedef UInt32 MusicDeviceInstrumentID, MusicDeviceGroupID, NoteInstanceID;
struct AudioComponentDescription { OSType componentType, componentSubType, componentManufacturer; UInt32 componentFlags, componentFlagsMask; };
typedef OSStatus (*AudioComponentMethod) (void* self, ...);
struct AudioComponentPlugInInterface {
	OSStatus (*Open) (void* self, AudioComponentInstance);
	OSStatus (*Close) (void* self);
	AudioComponentMethod (*Lookup) (SInt16 selector);
	void* reserved;
};
struct AudioStreamBasicDescription { Float64 mSampleRate; UInt32 mFormatID, mFormatFlags, mBytesPerPacket, mFramesPerPacket, mBytesPerFrame, mChannelsPerFrame, mBitsPerChannel, mReserved; };
struct AudioBuffer { UInt32 mNumberChannels, mDataByteSize; void* mData; };
struct AudioBufferList { UInt32 mNumberBuffers; AudioBuffer mBuffers[1]; };
struct SMPTETime { SInt16 mSubframes, mSubframeDivisor; UInt32 mCounter, mType, mFlags; SInt16 mHours, mMinutes, mSeconds, mFrames; };
struct AudioTimeStamp { Float64 mSampleTime; UInt64 mHostTime; Float64 mRateScalar; UInt64 mWordClockTime; SMPTETime mSMPTETime; UInt32 mFlags, mReserved; };
typedef OSStatus (*AURenderCallback) (void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32 bus, UInt32 frames, AudioBufferList*);
typedef void (*AudioUnitPropertyListenerProc) (void*, AudioUnit, AudioUnitPropertyID, AudioUnitScope, AudioUnitElement);
struct AUPreset { SInt32 presetNumber; CFStringRef presetName; };
struct AUChannelInfo { SInt16 inChannels, outChannels; };
struct AudioUnitCocoaViewInfo { CFURLRef mCocoaAUViewBundleLocation; CFStringRef mCocoaAUViewClass[1]; };
typedef OSStatus (*HostCallback_GetBeatAndTempo) (void*, Float64* beat, Float64* tempo);
typedef OSStatus (*HostCallback_GetMusicalTimeLocation) (void*, UInt32*, Float32*, UInt32*, Float64*);
typedef OSStatus (*HostCallback_GetTransportState) (void*, Boolean* playing, Boolean* changed, Float64* sample, Boolean* cycling, Float64* start, Float64* end);
typedef OSStatus (*HostCallback_GetTransportState2) (void*, Boolean* playing, Boolean* recording, Boolean* changed, Float64* sample, Boolean* cycling, Float64* start, Float64* end);
struct HostCallbackInfo {
	void* hostUserData;
	HostCallback_GetBeatAndTempo beatAndTempoProc;
	HostCallback_GetMusicalTimeLocation musicalTimeLocationProc;
	HostCallback_GetTransportState transportStateProc;
	HostCallback_GetTransportState2 transportStateProc2;
};
#pragma pack(push, 4)
struct MIDIPacket { UInt64 timeStamp; uint16_t length; uint8_t data[256]; };
struct MIDIPacketList { UInt32 numPackets; MIDIPacket packet[1]; };
#pragma pack(pop)
typedef OSStatus (*AUMIDIOutputCallback) (void*, const AudioTimeStamp*, UInt32 output, const MIDIPacketList*);
struct AUMIDIOutputCallbackStruct { AUMIDIOutputCallback midiOutputCallback; void* userData; };
}
enum { noErr = 0, kAudio_ParamError = -50 };
enum : UInt32 { kAudioFormatLinearPCM = 0x6c70636d, kAudioFormatFlagIsFloat = 1, kAudioFormatFlagIsBigEndian = 2, kAudioFormatFlagIsPacked = 8, kAudioFormatFlagIsNonInterleaved = 32 };
enum : UInt32 { kAudioUnitType_MusicDevice = 0x61756d75, kAudioUnitType_MIDIProcessor = 0x61756d69 };
enum : UInt32 { kAudioUnitScope_Global, kAudioUnitScope_Input, kAudioUnitScope_Output, kAudioUnitScope_Group, kAudioUnitScope_Part, kAudioUnitScope_Note, kAudioUnitScope_Layer, kAudioUnitScope_LayerItem };
enum : UInt32 { kAudioUnitRenderAction_PreRender = 1u << 2, kAudioUnitRenderAction_PostRender = 1u << 3, kAudioUnitRenderAction_OutputIsSilence = 1u << 4, kAudioUnitRenderAction_PostRenderError = 1u << 8 };
enum : UInt32 { kAudioUnitProperty_ClassInfo = 0, kAudioUnitProperty_SampleRate = 2, kAudioUnitProperty_ParameterList = 3, kAudioUnitProperty_ParameterInfo = 4,
	kAudioUnitProperty_StreamFormat = 8, kAudioUnitProperty_ElementCount = 11, kAudioUnitProperty_Latency = 12, kAudioUnitProperty_SupportedNumChannels = 13,
	kAudioUnitProperty_MaximumFramesPerSlice = 14, kAudioUnitProperty_TailTime = 20, kAudioUnitProperty_LastRenderError = 22, kAudioUnitProperty_HostCallbacks = 27,
	kAudioUnitProperty_ElementName = 30, kAudioUnitProperty_CocoaUI = 31, kAudioUnitProperty_PresentPreset = 36, kAudioUnitProperty_OfflineRender = 37,
	kAudioUnitProperty_MIDIOutputCallbackInfo = 47, kAudioUnitProperty_MIDIOutputCallback = 48, kAudioUnitProperty_ShouldAllocateBuffer = 51, kMusicDeviceProperty_InstrumentCount = 1000 };
enum { kAudioUnitErr_InvalidProperty = -10879, kAudioUnitErr_InvalidParameter = -10878, kAudioUnitErr_InvalidElement = -10877, kAudioUnitErr_FailedInitialization = -10875,
	kAudioUnitErr_TooManyFramesToProcess = -10874, kAudioUnitErr_FormatNotSupported = -10868, kAudioUnitErr_Uninitialized = -10867, kAudioUnitErr_InvalidScope = -10866,
	kAudioUnitErr_PropertyNotWritable = -10865, kAudioUnitErr_InvalidPropertyValue = -10851, kAudioUnitErr_PropertyNotInUse = -10850, kAudioUnitErr_Initialized = -10849 };
enum { kAudioUnitInitializeSelect = 1, kAudioUnitUninitializeSelect = 2, kAudioUnitGetPropertyInfoSelect = 3, kAudioUnitGetPropertySelect = 4, kAudioUnitSetPropertySelect = 5,
	kAudioUnitGetParameterSelect = 6, kAudioUnitSetParameterSelect = 7, kAudioUnitResetSelect = 9, kAudioUnitAddPropertyListenerSelect = 0xa, kAudioUnitRemovePropertyListenerSelect = 0xb,
	kAudioUnitRenderSelect = 0xe, kAudioUnitAddRenderNotifySelect = 0xf, kAudioUnitRemoveRenderNotifySelect = 0x10, kAudioUnitScheduleParametersSelect = 0x11,
	kAudioUnitRemovePropertyListenerWithUserDataSelect = 0x12, kMusicDeviceMIDIEventSelect = 0x101, kMusicDeviceSysExSelect = 0x102, kMusicDevicePrepareInstrumentSelect = 0x103,
	kMusicDeviceReleaseInstrumentSelect = 0x104, kMusicDeviceStartNoteSelect = 0x105, kMusicDeviceStopNoteSelect = 0x106 };
