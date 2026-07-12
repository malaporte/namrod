#define PLUG_NAME "Namrod"
#define PLUG_MFR "Namrod"
#define PLUG_VERSION_HEX 0x00010000
#define PLUG_VERSION_STR "1.0.0"
#define PLUG_UNIQUE_ID 'UsBP'
#define PLUG_MFR_ID 'Nmrd'
#define PLUG_URL_STR "https://iplug2.github.io"
#define PLUG_EMAIL_STR "spam@me.com"
#define PLUG_COPYRIGHT_STR "Copyright 2026 Namrod"
#define PLUG_CLASS_NAME Namrod

#define BUNDLE_NAME "Namrod"
#define BUNDLE_MFR "Namrod"
#define BUNDLE_DOMAIN "com"

#define SHARED_RESOURCES_SUBPATH "Namrod"

// Standalone note: the audio settings dialog's input channel pickers aren't
// actually wired to anything in this iPlug2 fork's RtAudio host (firstChannel
// is hardcoded to 0 - see IPlugAPP_host.cpp), so the app always opens the
// device's first MaxNChannels(kInput) physical inputs regardless of what's
// selected there. Keeping a 2-input-channel permutation here ensures both of
// a typical 2-in audio interface's physical inputs get captured - whichever
// one a mono guitar cable is actually plugged into - rather than only ever
// reading physical input 1. ProcessBlock combines whichever channels come in.
#define PLUG_CHANNEL_IO "1-1 1-2 2-2"

#define PLUG_LATENCY 0
#define PLUG_TYPE 0
#define PLUG_DOES_MIDI_IN 0
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 0
#define PLUG_HAS_UI 1
#define PLUG_WIDTH 600
#define PLUG_HEIGHT 600
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 0

#define AUV2_ENTRY Namrod_Entry
#define AUV2_ENTRY_STR "Namrod_Entry"
#define AUV2_FACTORY Namrod_Factory
#define AUV2_VIEW_CLASS Namrod_View
#define AUV2_VIEW_CLASS_STR "Namrod_View"

#define AAX_TYPE_IDS 'IEF1', 'IEF2'
#define AAX_TYPE_IDS_AUDIOSUITE 'IEA1', 'IEA2'
#define AAX_PLUG_MFR_STR "Namrod"
#define AAX_PLUG_NAME_STR "Namrod\nIPEF"
#define AAX_PLUG_CATEGORY_STR "Effect"
#define AAX_DOES_AUDIOSUITE 1

#define VST3_SUBCATEGORY "Fx"

#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64

#define ROBOTO_FN "Roboto-Regular.ttf"
