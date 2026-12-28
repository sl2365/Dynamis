#include "../source/CentreDetent.h"
#include <cassert>
#include <iostream>

int main()
{
    using namespace dca::centreDetent;
    for (auto mode : { Interaction::drag, Interaction::fineDrag, Interaction::wheel })
    {
        assert(snap(12.0, 0.0, 0.49, 0.56, 0.5, mode) == 0.0);
        assert(snap(-12.0, 0.0, 0.51, 0.44, 0.5, mode) == 0.0);
        assert(snap(0.0, 0.0, 0.51, 0.5, 0.5, mode) == 0.0);
        // No endpoint detents, in either direction.
        assert(snap(-99.9, 0.0, 0.0, 0.0005, 0.5, mode) == -99.9);
        assert(snap(99.9, 0.0, 1.0, 0.9995, 0.5, mode) == 99.9);
        assert(snap(-100.0, 0.0, 0.0005, 0.0, 0.5, mode) == -100.0);
        assert(snap(100.0, 0.0, 0.9995, 1.0, 0.5, mode) == 100.0);
        // Asymmetric bipolar range and MIX's encoded centre.
        assert(snap(1.0, 0.0, 0.3, 0.4, 1.0 / 3.0, mode) == 0.0);
        assert(snap(55.0, 50.0, 0.49, 0.55, 0.5, mode) == 50.0);
        assert(snap(45.0, 50.0, 0.51, 0.45, 0.5, mode) == 50.0);
    }
    assert(snap(2.0, 0.0, 0.53, 0.51, 0.5, Interaction::drag) == 0.0);
    assert(snap(-2.0, 0.0, 0.47, 0.49, 0.5, Interaction::drag) == 0.0);
    assert(snap(2.0, 0.0, 0.505, 0.51, 0.5, Interaction::drag) == 2.0);
    assert(snap(4.0, 0.0, 0.5, 0.52, 0.5, Interaction::drag) == 4.0);
    for (auto mode : { Interaction::fineDrag, Interaction::wheel })
    {
        assert(snap(0.1, 0.0, 0.5, 0.5005, 0.5, mode) == 0.1);
        assert(snap(-0.1, 0.0, 0.5, 0.4995, 0.5, mode) == -0.1);
        assert(snap(0.1, 0.0, 0.51, 0.5005, 0.5, mode) == 0.1);
        assert(snap(50.1, 50.0, 0.5, 0.501, 0.5, mode) == 50.1);
    }
    std::cout << "Centre detent tests passed\n";
}
