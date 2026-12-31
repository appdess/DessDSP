// DessAmp is the public name. Preserve the technical identifiers for saved sessions.
#define PLUG_NAME "DessAmp"
#define PLUG_MFR "Alexander Dess"
#define PLUG_VERSION_HEX 0x000205
#define PLUG_VERSION_STR "0.2.5"
#define PLUG_UNIQUE_ID 'DV1S'
#define PLUG_MFR_ID 'AdMs'
#define PLUG_URL_STR "https://dessmetal.com"
#define PLUG_EMAIL_STR "info@dessmetal.com"
#define PLUG_COPYRIGHT_STR "Copyright 2026 Alexander Dess; Original content Copyright Steven Atkinson"
#define PLUG_CLASS_NAME NeuralAmpModeler
#define BUNDLE_NAME "DessAmpVanta"
#define BUNDLE_MFR "AlexanderDess"
#define BUNDLE_DOMAIN "com"

#define SHARED_RESOURCES_SUBPATH "DessAmpVanta"

#ifdef APP_API
  #define PLUG_CHANNEL_IO "1-2"
#else
  #define PLUG_CHANNEL_IO "1-1 1-2 2-2"
#endif

#define PLUG_LATENCY 0
#define PLUG_TYPE 0
#define PLUG_DOES_MIDI_IN 1
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 1
#define PLUG_HAS_UI 1
#define PLUG_WIDTH 1280
#define PLUG_HEIGHT 800
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 0
#define PLUG_MAX_WIDTH PLUG_WIDTH * 4
#define PLUG_MAX_HEIGHT PLUG_HEIGHT * 4

#define AUV2_ENTRY DessAmp_Entry
#define AUV2_ENTRY_STR "DessAmp_Entry"
#define AUV2_FACTORY DessAmp_Factory
#define AUV2_VIEW_CLASS DessAmpVanta_View
#define AUV2_VIEW_CLASS_STR "DessAmpVanta_View"

#define DESSAMP_MSG_TAG_OPEN_DOCUMENT 10

#define VST3_SUBCATEGORY "Fx"

#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64

#define ROBOTO_FN "Roboto-Regular.ttf"
#define ROBOTO_SEMIBOLD_FN "Roboto-SemiBold.ttf"
#define MICHROMA_FN "Michroma-Regular.ttf"

#define DESSAMP_CAB_FN "DessAmp/studio-cab@2x.png"
#define VANTA_HEAD_FN "DessAmp/vanta@2x.png"
#define VANTA_GREEN_FN "DessAmp/vanta-green@2x.png"
#define VANTA_BLUE_FN "DessAmp/vanta-blue@2x.png"
#define VANTA_FIRE_FN "DessAmp/vanta-fire@2x.png"
#define VANTA_DIAL_FN "DessAmp/vanta-dial@2x.png"
#define VANTA_SWITCH_FN "DessAmp/vanta-switch@2x.png"
#define VANTA_PRE_FN "DessAmp/vanta-pedals-pre@2x.png"
#define VANTA_TREADLE_FN "DessAmp/vanta-treadle@2x.png"
#define VANTA_POST_FN "DessAmp/vanta-pedals-post@2x.png"
#define VANTA_MIC_FN "DessAmp/vanta-mic@2x.png"
#ifdef APP_API
  #define APP_UI_ONLY_ENV "DESSAMP_VANTA_UI_ONLY"
  #define APP_DEFAULT_BUFFER_SIZE 128
  #define APP_DEFAULT_SAMPLE_RATE 48000
#endif
