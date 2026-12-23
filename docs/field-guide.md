# A field guide to Oneiric Meridian

[Back to the README](../README.md) · **Tab** changes worlds · **1–5** jump to a viewpoint · **F** lets you fly

In VR, use **Y** for worlds, **X** for viewpoints and **B** for flight. Each place remembers where you left it until you quit.

## The Long Quiet

[![A skyline rising above the fog, framed by a colossal gate](screenshots/vault.jpg)](screenshots/vault.jpg)

Start in the yellow flowers. The figure on the ridge gives you a sense of how far away those pillars are. Fly up the face of one and look along the underside of the canopy. Keep climbing. There’s a city on the roof.

**1** The threshold · **2** The pilgrim · **3** Suspension · **4** The choir · **5** Above the vault

`./build/worlds --world long-quiet --view 5` · [How the canopy is built](../src/long_quiet.cpp)

## Afterimage

[![Copper rings and suspended light inside the relay](screenshots/spindle.jpg)](screenshots/spindle.jpg)

Follow the causeway to the relay, then step off the edge and watch the water around your feet. Look up from the base of the spindle at **2**. From the gallery at **3**, the rings give way to an eclipse. Fly out past the copper vanes for a view back across the flooded district.

**1** The causeway · **2** The spindle · **3** Sundown · **4** Copper vanes · **5** Above the signal

`./build/worlds --world afterimage --view 2` · [Inside the relay](../src/afterimage.cpp)

## The Painted Quarter

[![A bell tower and rooftops cutting into clouds of yellow and blue pigment](screenshots/bells.jpg)](screenshots/bells.jpg)

Turn around at the start to find the dye basin. On the right of the square, stairs climb to a loggia overlooking the procession. Walk through the powder to the vaulted passage, then fly up past the bells to see where the colors meet over the rooftops.

**1** The procession · **2** The loggia · **3** Lantern court · **4** The bells · **5** Above the kites

`./build/worlds --world painted-quarter --view 4` · [Building the quarter](../src/painted_quarter.cpp) · [Mixing the pigments](../src/pigments.cpp)

## The White Meridian

[![Looking down the twin white blades to the city and the sea](screenshots/crown.jpg)](screenshots/crown.jpg)

The city stands on a platform in the strait. Viewpoints **2** and **3** put you on opposite shores. On desktop, press **L** to keep the 1,796 m tower upright as you look up.

To reach the observation terrace on foot, start in the meadow at **1**. Follow the silver path under the platform. Stand between the light strips on a lift car and press **E** (**A** in VR). Walk through the tall arch and follow the cyan chevrons to the left. Take the express lift and turn around to watch the city fall away. The terrace is 1,470 m above the water. In flight, you can land on either tip of the tower.

**1** The green approach · **2** The turquoise strait · **3** The cloud shore · **4** The upper city · **5** The crown

`./build/worlds --world white-meridian --view 5` · [Islands, lifts and the tower](../src/white_meridian.cpp)

## Vespers

[![A dark figure standing at the feet of the stones under a turbulent sky](screenshots/mourners.jpg)](screenshots/mourners.jpg)

Walk up the ochre bank past the figures in black. Turn back at the first stone to find the broken gate across the plain, or follow the stones toward the mourners. You can land on any of the 34 stones.

The storm hides the far side of the O’Neill cylinder. To fly a full circuit, press **1**, switch to flight with **F**, rise clear of the stones and hold **D**. The ground wraps around after 30.72 km. Use the wheel and **Shift** to pick up speed.

**1** The procession · **2** At the foot · **3** The breach · **4** The mourners · **5** Long shadows

`./build/worlds --world vespers --view 4` · [The stones](../src/vespers.cpp) · [The curved plain](../shaders/waste.vert) · [The storm](../shaders/tempest.frag)
