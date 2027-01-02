#ifndef UF_FRONT_STATE_H
#define UF_FRONT_STATE_H
/* Stand-in for the guitar side: everything passes through, the cabinet is a plain low-pass.
 * For work on the stereo half alone (UF_STUB=1). */
typedef struct { bool on; } uf_gate;
typedef struct { bool on; } uf_drive;
typedef struct { bool on; } uf_amp;
typedef struct { bool on; float z; } uf_cab;
typedef struct { float x; } uf_tuner;
#endif
