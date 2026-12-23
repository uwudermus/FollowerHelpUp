#pragma once
// What the two of a pair hold in their hands is made too small to see while it
// plays (core/HandFade.h): the hand that takes the other's is empty. Only what
// is in the hands; a sword in its sheath or a bow on the back stays as it is,
// and so does a spell's light. Game thread; the state lock (game/State.h) held for
// all but TickHands, which takes it itself.

namespace RE
{
class Actor;
}

namespace fhu::game
{

// From now on, until FillHands. Nothing without a weapon drawn. More than once
// is once.
void EmptyHands(RE::Actor *actor);

// Their size given back, over the fade's time.
void FillHands(RE::Actor *actor);

// Every frame: the fade, and whatever came into the hands since.
void TickHands(float seconds);

// All of it back at once: a save, a load, a new game.
void FillAllHands();

} // namespace fhu::game
