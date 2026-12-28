#include "reset_button.h"
#include <cassert>
#include <initializer_list>

int main() {
    for (int duration : {100, 2999, 3000, 5000, 9999, 10000, 12000}) {
        ResetButton boot;
        assert(!boot.sample(false, 0));
        assert(!boot.sample(false, 100));
        for (int t=0; t<duration; t+=100) assert(!boot.sample(true, 200+t));
        assert(!boot.sample(false, 200+duration));
        assert(boot.sample(false, 300+duration) == (duration>=10000));
        assert(boot.take_setup() == (duration>=3000 && duration<10000));
        assert(!boot.take_setup());
    }
    ResetButton button;
    // A button held when the task starts must be released before any hold counts.
    for (int t = 0; t <= 12000; t += 100) assert(!button.sample(true, t));
    assert(!button.sample(false, 12100));
    assert(!button.sample(false, 12200));

    // A short press and a hold just below the threshold never reset.
    assert(!button.sample(true, 12300));
    assert(!button.sample(false, 12400));
    assert(!button.sample(false, 12500));
    for (int t = 12600; t < 22599; t += 100) assert(!button.sample(true, t));
    assert(!button.sample(false, 22599));
    assert(!button.sample(false, 22699));

    // Reset once, after a full hold followed by a stable release.
    for (int t = 22700; t < 32700; t += 100) assert(!button.sample(true, t));
    assert(!button.sample(false, 32700));
    assert(!button.sample(false, 32799));
    assert(button.sample(false, 32800));
    assert(!button.sample(false, 33000));

    // Contact bounce during a hold must not trigger while still pressed.
    for (int t = 33100; t <= 43500; t += 100) assert(!button.sample(true, t));
    assert(!button.sample(false, 43520));
    assert(!button.sample(true, 43540));
    assert(!button.sample(false, 43600));
    assert(button.sample(false, 43700));

    // A long scheduling gap cannot count as observed button time.
    assert(!button.sample(true, 43800));
    assert(!button.sample(false, 55000));
    assert(!button.sample(false, 55100));
}
