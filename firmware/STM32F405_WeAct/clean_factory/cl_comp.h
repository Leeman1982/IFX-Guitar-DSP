#ifndef CL_COMP_H
#define CL_COMP_H
/* Three compressors.  [SCH] schematic, [PUB] published spec, [EST] my estimate. */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { CL_DYNACOMP, CL_DBX160, CL_1176, CL_COMPS };

typedef struct {
    /* set by the main loop */
    volatile uint8_t type;
    volatile bool    on;
    volatile float   amount, level;        /* 0..1, linear gain                    */
    /* audio side */
    uint8_t cur;
    float fade, lvl, amt;
    float z1, z2, vo, hp;                  /* Dyna Comp: input network, load, output cap */
    float w[2], vc;                        /*   detector coupling caps, control cap */
    float ms, g;                           /* dbx: mean square, gain               */
    float cv;                              /* 1176: FET control voltage            */
    float b0, b1, b2, a1, a2;              /* Dyna Comp input network              */
    float drive, makeup, thr, rs;          /* derived from amount                  */
    float amtDone; uint8_t curDone;
} cl_comp;

void cl_comp_init(cl_comp *c);
void cl_comp_run(cl_comp *c, const float *in, float *out, int n);      /* n <= 16 */
#ifdef __cplusplus
}
#endif
#endif
