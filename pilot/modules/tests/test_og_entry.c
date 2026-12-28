#include <assert.h>
#include <stdint.h>
#include "../videomodel/og_entry.h"
int main(void){
    assert(og_proxy_allowed(1,0) && og_proxy_allowed(1,1));
    assert(!og_proxy_allowed(0,1) && !og_proxy_allowed(2,0));
    assert(og_proxy_allowed(0,0)==PILOT_OG_PROXY_TEST);
    assert(og57_context(0,0,0,0));
    assert(og57_context(1,1,0,1)==PILOT_OG57_MOVIE_LAB);
    assert(!og57_context(1,1,1,1) && !og57_context(1,0,0,1));
    assert(!og57_context(1,1,0,0) && !og57_context(2,1,0,1));
}
