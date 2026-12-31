#ifndef DND_RUNTIME_FEATURES_H
#define DND_RUNTIME_FEATURES_H

/* A generated bundle defines DND_SELECTIVE_RUNTIME and the features it links.
 * The repository Makefile and standalone host fixtures retain the full runtime.
 * DND_GAMECUBE_STORAGE still selects the libogc backend across the runtime.
 * DND_FEATURE_CARD supplies memory cards and shared mount state.
 * DND_FEATURE_STORAGE adds filesystem volumes, streams and file operations. */
#ifndef DND_SELECTIVE_RUNTIME
#define DND_FEATURE_ARAM 1
#define DND_FEATURE_AUDIO 1
#define DND_FEATURE_AUDIO_CODECS 1
#define DND_FEATURE_AUDIO_FILES 1
#define DND_FEATURE_CARD 1
#define DND_FEATURE_CARD_MANAGER 1
#define DND_FEATURE_DOL 1
#define DND_FEATURE_DOL_FILES 1
#define DND_FEATURE_MODELS 1
#define DND_FEATURE_MODEL_FILES 1
#define DND_FEATURE_MODEL_RESIDENCY 1
#define DND_FEATURE_NETWORK 1
#define DND_FEATURE_STORAGE 1
#endif

#endif
