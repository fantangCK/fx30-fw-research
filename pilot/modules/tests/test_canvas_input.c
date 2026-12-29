#include <assert.h>
#include <stdio.h>
#include "../pilot_canvas/input.h"
int main(void) {
    InputFocus f={5,0,1,1,1,1};
    assert(!input_owner(f,5,1) && !input_owner(f,4,0) && input_owner(f,5,0)==EDITOR);
    f.editor=0; assert(input_owner(f,5,0)==SIGMA);
    f.sigma=0; assert(input_owner(f,5,0)==MONITOR);
    f.dialog=1; assert(!input_owner(f,5,0));
    Touch t={0};
    assert(gesture(&t,0,1,1,1)==INPUT_CAPTURE && gesture(&t,2,8,1,500)==INPUT_TAP);
    assert(!gesture(&t,2,8,1,500));
    gesture(&t,0,1,1,100); assert(gesture(&t,2,1,1,600)==INPUT_HOLD);
    gesture(&t,0,1,1,100); assert(gesture(&t,1,9,1,101)==INPUT_DRAG);
    assert(gesture(&t,2,1,1,102)==INPUT_DROP);
    gesture(&t,0,1,1,100); assert(!gesture(&t,2,640,1,101));
    puts("OK: input priority, stale events, 499/500 ms, tap/drag distinction");
}
