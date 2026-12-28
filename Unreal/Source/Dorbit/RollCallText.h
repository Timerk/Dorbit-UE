#pragma once

// Roll Call briefings and recovered transmissions from side_quests.gd and
// side_dialogue.gd at Dorbit 8f50b76e. Text only, no recorded audio.
namespace DorbitFlight::RollCall
{
struct Job
{
    const char *title, *contact, *type, *brief, *task, *tip, *decision;
    const char* choices[2];
    const char* after[2];
    const char* log[5];
};

inline constexpr Job Jobs[] = {
    {
        "One Breath Left", "Chief Engineer Tomas Brell", "SEARCH & RESCUE",
        "I welded the bunks on the night ferry. Twenty-three of them. The wreck report says she sailed empty. So who keeps fogging up the glass on the emergency camera?",
        "Wake the ferry transponder and find the missing lifeboat.",
        "Follow the receiver pulses. They quicken as you close in. Brake beside the boat to seal the rescue sleeve.",
        "Mara survived thirty years in that freezer. She put twenty-two miners on a tug and flew the empty ferry as bait. Her testimony gets their families thirty years of back pay. It also gives the company her address.",
        {"File her testimony",
         "Give her a new name"},
        {"Twenty-two pay envelopes arrive at the dock. Mara sits down beside the first family and starts telling them where she last saw their boy.",
         "The nurse asks what name to put on the wristband. Mara reads the label on my toolbox. Looks like I've got a sister."},
        {"BRELL   /   There! A heartbeat under the carrier. Follow the pulse.",
         "MARA   /   You can cut the sleeve now. Please, don't put my name on the radio."},
    },
    {
        "The Graveyard Shift", "Commander Rhea Vance", "PRECISION FLIGHT",
        "A tug slipped out of Kepler with twenty-two miners in its ballast tanks. The company filed a theft report. Under property stolen, they listed the crew. Fly the old sling at launch speed to recover the cockpit tapes.",
        "Cross five sling rings at 50 m/s or faster.",
        "Boost on the straightaways. Line up the next ring as you pass through. Missed rings work from either side.",
        "That last recording puts the tug in a blind spot. I checked today's patrols. The gap is still there. We could run medicine through tonight, but a convoy will give away the crossing.",
        {"Send the convoy",
         "Keep the passage secret"},
        {"The gap closed at dawn. The clinic sent a picture of a shelf full of insulin. I've pinned it over the tactical display.",
         "I wiped the route from the convoy charts. Three little heat signatures slipped through last night, running dark. I let them go."},
        {"TUG   /   Tank one sealed. Someone take a head count.",
         "TUG   /   Twenty-one. Count again.",
         "TUG   /   Anyone checked the engineer's locker?",
         "TUG   /   Twenty-two. Kid's got his father's boots on.",
         "TUG   /   All hands, feet against the bulkhead. See you at Ashfall."},
    },
    {
        "The Empty Choir", "Dr. Imani Sato", "SIGNAL PUZZLE",
        "The yard cast three bells from the wreck of a tug. A child left a rhyme on the inspection hatch. I tried playing it on the piano. Something inside the bells knocked back.",
        "Ring all three bells in a four-note watch call.",
        "First and last must sound the same. Keel takes second, Crown won't start the game. Slow beside each bell to sound it.",
        "Twenty-two voices answered roll call. They've been living in the metal since the tug broke up. One asks me to open a channel to her son. Another begs me to let them sleep.",
        {"Connect the families",
         "Silence the bells"},
        {"We gave each family a minute. The first caller spent hers holding the receiver up to a purring cat. From the yard came a very small laugh.",
         "The metal cooled. On the way out I tapped the hatch twice, out of habit. For the first time in thirty years the yard kept quiet."},
        {"A hammer strikes the inside of the hull.",
         "Two knocks. A pause. Someone draws breath.",
         "A woman whispers, \"Once more. Start where you started.\"",
         "Twenty-two voices answer at once. \"Present.\""},
    },
};
}
