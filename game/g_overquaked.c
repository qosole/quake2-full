// OVERQUAKED BEGIN
// g_overquaked.c -- kitchen stations and the rest of the Overquaked game logic

#include "g_local.h"

// one row per cooking station
// table layout copied from spawns[] in g_spawn.c
typedef struct
{
	char	*classname;
	char	*name;			// shown to the player when they touch the station
	char	*model;
	vec3_t	mins, maxs;		// copied from that monster's SP_monster_* function
	float	forward, right;	// where the station goes relative to the player
	void	(*touch)(edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);	// runs when the player walks into it
} station_t;

void station_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void pantry_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void trash_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void oven_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void plate_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void board_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void pot_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void pan_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void sink_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void add_dirty_plate (void);
void counter_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);
void counter_think (edict_t *self);
void drop_powerup (edict_t *customer);

// copied from use_target_spawner in g_target.c
void ED_CallSpawn (edict_t *ent);

// layout that i'm trying to make:
/*
		   Serving Counter

Pantry
Cutting Board              Plate
			  (player)     Sink
Oven                       Frying Pan
Pot

				Trash
*/
static station_t stations[] =
{
	// left counter, front to back
	{"station_pantry",	"Pantry",			"models/monsters/medic/tris.md2",		{-24, -24, -24}, {24, 24, 32},	173,	-154,	pantry_touch},
	{"station_board",	"Cutting Board",	"models/monsters/berserk/tris.md2",		{-16, -16, -24}, {16, 16, 32},	58,		-154,	board_touch},
	{"station_oven",	"Oven",				"models/monsters/gladiatr/tris.md2",	{-32, -32, -24}, {32, 32, 64},	-58,	-154,	oven_touch},
	{"station_pot",		"Pot",				"models/monsters/tank/tris.md2",		{-32, -32, -16}, {32, 32, 72},	-173,	-154,	pot_touch},

	// right counter, front to back
	{"station_plate",	"Plate",			"models/monsters/soldier/tris.md2",		{-16, -16, -24}, {16, 16, 32},	86,		154,	plate_touch},
	{"station_sink",	"Sink",				"models/monsters/flipper/tris.md2",		{-16, -16, 0}, {16, 16, 32},	0,		154,	sink_touch},
	{"station_pan",		"Frying Pan",		"models/monsters/gunner/tris.md2",		{-16, -16, -24}, {16, 16, 32},	-86,	154,	pan_touch},

	// ends of the aisle, directly in front of and behind the player, close to the walls at the q2dm1 spawn point
	{"station_counter",	"Serving Counter",	"models/monsters/infantry/tris.md2",	{-16, -16, -24}, {16, 16, 32},	256,	0,		counter_touch},
	{"station_trash",	"Trash",			"models/monsters/mutant/tris.md2",		{-32, -32, -24}, {32, 32, 48},	-240,	0,		trash_touch},
};

// copied from game.num_items in g_items.c
#define NUM_STATIONS	(int)(sizeof(stations) / sizeof(stations[0]))

// must be in the same order as ingredient_t in g_local.h
static char *ingredient_names[] =
{
	"Nothing",
	"Lettuce",
	"Tomato",
	"Onion",
	"Bread",
	"Cheese",
	"Meat",
	"Fish",
	"Potato",
	"Egg",
	"Rice",

	// finished dishes
	"Burger",
	"Salad",
	"Omelette",
	"Rice Bowl",
	"Fish & Chips"
};

// must be in the same order as foodstate_t in g_local.h
static char *state_names[] =
{
	"",
	"Sliced ",
	"Cooked ",
	"Steamed ",
	"Fried ",
	"Burnt "
};

// one row per recipe
typedef struct
{
	ingredient_t	dish;					// what the player gets when all of the food is on the plate
	food_t			food[MAX_PLATE_FOOD];	// empty slots at the end are ING_NONE
} recipe_t;

static recipe_t recipes[] =
{
	{DISH_BURGER,	{{ING_BREAD, FOOD_RAW}, {ING_MEAT, FOOD_COOKED}, {ING_CHEESE, FOOD_SLICED}}},
	{DISH_SALAD,	{{ING_LETTUCE, FOOD_SLICED}, {ING_TOMATO, FOOD_SLICED}, {ING_ONION, FOOD_SLICED}}},
	{DISH_OMELETTE,	{{ING_EGG, FOOD_STIRRED}, {ING_CHEESE, FOOD_SLICED}}},
	{DISH_RICE_BOWL,	{{ING_RICE, FOOD_STIRRED}, {ING_MEAT, FOOD_STIRRED}}},
	{DISH_FISH_CHIPS,	{{ING_FISH, FOOD_FLIPPED}, {ING_POTATO, FOOD_FLIPPED}}},
};

#define NUM_RECIPES		(int)(sizeof(recipes) / sizeof(recipes[0]))


// full name of a piece of food, like "Sliced Tomato"
char *food_name (ingredient_t item, foodstate_t state)
{
	return va ("%s%s", state_names[state], ingredient_names[item]);
}


// changes what the player is holding
// the configstring is the text that G_SetStats shows on the HUD, copied from ClientUserinfoChanged in p_client.c
void set_held_item (edict_t *ent, ingredient_t item, foodstate_t state)
{
	int		playernum;

	if (!ent || !ent->client) return;

	ent->client->held_item = item;
	ent->client->held_state = state;

	playernum = ent-g_edicts-1;
	gi.configstring (CS_GENERAL+playernum, food_name (item, state));
}


// returns true once each time the player walks into a station
// copied from door_touch in g_func.c, except that the cooldown restarts on every touch,
// so it can't run out until the player stops pushing
qboolean station_bumped (edict_t *self)
{
	qboolean	bumped;

	if (!self) return false;

	bumped = (level.time >= self->touch_debounce_time);
	self->touch_debounce_time = level.time + 0.15;	// debounce_time = touch cooldown

	return bumped;
}


// for stations that don't do anything yet: just shows the name
// plane and surf are NULL when a player walks into the station (see ClientThink in p_client.c), so don't check them
void station_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	gi.centerprintf (other, "%s", self->message);
}


// each bump swaps what the player is holding for the next ingredient in the list
void pantry_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	ingredient_t	item;

	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	// don't replace food that's already been prepared, or a finished dish
	if (other->client->held_state != FOOD_RAW || other->client->held_item >= NUM_INGREDIENTS)
	{
		gi.centerprintf (other, "Your hands are full");
		return;
	}

	item = other->client->held_item + 1;
	if (item == NUM_INGREDIENTS)
		item = ING_NONE + 1;	// back to the first ingredient

	set_held_item (other, item, FOOD_RAW);
	gi.centerprintf (other, "%s", food_name (item, FOOD_RAW));
}


// empties the player's hands
void trash_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	if (!other->client->held_item)
	{
		gi.centerprintf (other, "Your hands are empty");
		return;
	}

	gi.centerprintf (other, "Threw away %s", food_name (other->client->held_item, other->client->held_state));

	// a dish's plate goes to the sink (see the WASH MINIGAME)
	if (other->client->held_item >= NUM_INGREDIENTS)
		add_dirty_plate ();

	set_held_item (other, ING_NONE, FOOD_RAW);
}


// makes a station glow a color, or stop glowing if color is 0
// copied from G_SetClientEffects in p_view.c
void set_station_glow (edict_t *self, int color)
{
	if (!self) return;

	if (color)
		self->s.effects |= EF_COLOR_SHELL;
	else
		self->s.effects &= ~EF_COLOR_SHELL;
	self->s.renderfx = color;
}


// moves the food that's inside a station into the player's hands
void take_food_out (edict_t *self, edict_t *other)
{
	if (!self || !other) return;
	if (!other->client) return;

	if (other->client->held_item)
	{
		gi.centerprintf (other, "Your hands are full");
		return;
	}

	set_held_item (other, self->held_item, self->held_state);
	gi.centerprintf (other, "%s", food_name (self->held_item, self->held_state));

	self->held_item = ING_NONE;
	self->held_state = FOOD_RAW;
	self->nextthink = 0;	// cancel the oven's burn timer or the pot's stirring
	set_station_glow (self, 0);
}


// COOK MINIGAME
// put raw meat in the oven, wait for it to cook, and take it out before it burns
// yellow glow = cooking, green glow = cooked, red glow = burnt
#define OVEN_COOK_TIME	8		// seconds until the food is cooked
#define OVEN_BURN_TIME	6		// seconds after that until it burns

// think function: the food was left in the oven for too long
void oven_burn (edict_t *self)
{
	if (!self) return;

	// the Environment Suit stops the food burning, so check again in a second (see POWERUPS)
	if (self->activator && self->activator->client && self->activator->client->enviro_framenum > level.framenum)
	{
		self->nextthink = level.time + 1;
		return;
	}

	self->held_state = FOOD_BURNT;
	set_station_glow (self, RF_SHELL_RED);

	if (!self->activator) return;
	gi.centerprintf (self->activator, "The %s burned!", ingredient_names[self->held_item]);
}


// think function: the food is ready, so start the timer for burning it
void oven_done (edict_t *self)
{
	if (!self) return;

	self->held_state = FOOD_COOKED;
	set_station_glow (self, RF_SHELL_GREEN);

	// timer copied from fire_grenade2 in g_weapon.c
	self->nextthink = level.time + OVEN_BURN_TIME;
	self->think = oven_burn;

	if (!self->activator) return;
	gi.centerprintf (self->activator, "The %s is cooked!", ingredient_names[self->held_item]);
}


void oven_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	// the oven is empty: try to put food in
	if (!self->held_item)
	{
		if (!other->client->held_item)
		{
			gi.centerprintf (other, "%s", self->message);
			return;
		}
		if (other->client->held_item != ING_MEAT || other->client->held_state != FOOD_RAW)
		{
			gi.centerprintf (other, "You can't cook %s", food_name (other->client->held_item, other->client->held_state));
			return;
		}

		self->held_item = other->client->held_item;
		self->held_state = FOOD_RAW;
		set_held_item (other, ING_NONE, FOOD_RAW);

		// timer copied from fire_grenade2 in g_weapon.c
		self->nextthink = level.time + OVEN_COOK_TIME;
		self->think = oven_done;

		// the Rebreather cooks twice as fast (see POWERUPS)
		if (other->client->breather_framenum > level.framenum)
			self->nextthink = level.time + OVEN_COOK_TIME / 2.0;

		self->activator = other;	// who to tell when it's done
		set_station_glow (self, RF_SHELL_RED|RF_SHELL_GREEN);	// red + green = yellow
		gi.centerprintf (other, "Cooking the %s...", ingredient_names[self->held_item]);
		return;
	}

	// the food isn't ready yet
	if (self->held_state == FOOD_RAW)
	{
		gi.centerprintf (other, "Still cooking");
		return;
	}

	// the food is cooked or burnt
	take_food_out (self, other);
}


// PLATE
// put all of the food in a recipe on the plate, then take the finished dish
// yellow glow = some food on it, green glow = dish is ready
// the plate station uses count = clean plates left, including the one the food is on (see the WASH MINIGAME)

// how many pieces of food are on a plate or in a recipe
int count_food (food_t *food)
{
	int		i;

	if (!food) return 0;

	for (i = 0; i < MAX_PLATE_FOOD; i++)
	{
		if (!food[i].item)
			break;
	}

	return i;
}


// returns true if this food is on a plate or in a recipe
qboolean has_food (food_t *food, ingredient_t item, foodstate_t state)
{
	int		i;

	if (!food) return false;

	for (i = 0; i < count_food (food); i++)
	{
		if (food[i].item == item && food[i].state == state)
			return true;
	}

	return false;
}


// returns a recipe that uses everything on the plate, or NULL if there isn't one
recipe_t *find_recipe (edict_t *self)
{
	int		i, j;
	int		count;

	if (!self) return NULL;

	count = count_food (self->plate);
	for (i = 0; i < NUM_RECIPES; i++)
	{
		for (j = 0; j < count; j++)
		{
			if (!has_food (recipes[i].food, self->plate[j].item, self->plate[j].state))
				break;
		}

		if (j == count)		// got to the end, so everything matched
			return &recipes[i];
	}

	return NULL;
}


// shows the player a list of what's on the plate
// list building copied from Cmd_Players_f in g_cmds.c
void print_plate (edict_t *self, edict_t *other)
{
	int		i;
	char	small[64];
	char	large[1280];

	if (!self || !other) return;

	large[0] = 0;
	for (i = 0; i < count_food (self->plate); i++)
	{
		Com_sprintf (small, sizeof(small), "%s\n", food_name (self->plate[i].item, self->plate[i].state));
		strcat (large, small);
	}

	gi.centerprintf (other, "On the plate:\n%s", large);
}


void plate_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	recipe_t	*recipe;
	int			count;

	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	// there's a finished dish: it leaves on one of the clean plates
	if (self->held_item)
	{
		take_food_out (self, other);
		if (!self->held_item)	// the player took it
			self->count--;
		return;
	}

	count = count_food (self->plate);

	// empty hands: take back the last thing that was put on the plate
	if (!other->client->held_item)
	{
		if (!count)
		{
			gi.centerprintf (other, "%s (%i clean)", self->message, self->count);
			return;
		}

		self->held_item = self->plate[count-1].item;
		self->held_state = self->plate[count-1].state;
		self->plate[count-1].item = ING_NONE;
		take_food_out (self, other);

		if (count > 1)	// there's still food left on the plate
			set_station_glow (self, RF_SHELL_RED|RF_SHELL_GREEN);
		return;
	}

	if (has_food (self->plate, other->client->held_item, other->client->held_state))
	{
		gi.centerprintf (other, "There's already %s on the plate", food_name (other->client->held_item, other->client->held_state));
		return;
	}

	// nothing to put the food on (see the WASH MINIGAME)
	if (!self->count)
	{
		gi.centerprintf (other, "There are no clean plates");
		return;
	}

	// put the food on the plate, and take it off again if there's no recipe for it
	// count is always less than MAX_PLATE_FOOD here, because a full plate turns into a dish
	self->plate[count].item = other->client->held_item;
	self->plate[count].state = other->client->held_state;

	recipe = find_recipe (self);
	if (!recipe)
	{
		self->plate[count].item = ING_NONE;
		gi.centerprintf (other, "You can't add %s", food_name (other->client->held_item, other->client->held_state));
		return;
	}
	set_held_item (other, ING_NONE, FOOD_RAW);

	// that was the last thing in the recipe, so turn it all into a dish
	if (count_food (self->plate) == count_food (recipe->food))
	{
		memset (self->plate, 0, sizeof(self->plate));
		self->held_item = recipe->dish;
		self->held_state = FOOD_RAW;	// dishes don't have a state, so this keeps the name plain
		set_station_glow (self, RF_SHELL_GREEN);
		gi.centerprintf (other, "The %s is ready!", ingredient_names[recipe->dish]);
		return;
	}

	set_station_glow (self, RF_SHELL_RED|RF_SHELL_GREEN);	// red + green = yellow
	print_plate (self, other);
}


// SLICE MINIGAME
// put food on the cutting board, then shoot it until it's sliced
// while there's food on it, the board's health is how much more damage it takes to slice it,
// so T_Damage in g_combat.c does the counting (same idea as func_explosive in g_misc.c)
// yellow glow = waiting to be sliced, green glow = sliced
#define SLICE_HEALTH	40		// 4 blaster shots

// returns true if any recipe uses this food
qboolean recipe_uses (ingredient_t item, foodstate_t state)
{
	int		i;

	for (i = 0; i < NUM_RECIPES; i++)
	{
		if (has_food (recipes[i].food, item, state))
			return true;
	}

	return false;
}


// runs when a shot hits the food but doesn't finish slicing it
// T_Damage always calls this for stations, because they're flagged as monsters, so it can't be NULL
void board_pain (edict_t *self, edict_t *other, float kick, int damage)
{
	if (!self || !other) return;
	if (!other->client) return;

	// display progress as percentage
	gi.centerprintf (other, "Slicing the %s... %i%%", ingredient_names[self->held_item], (SLICE_HEALTH - self->health) * 100 / SLICE_HEALTH);
}


// runs when the board's health runs out, which means the food is sliced
void board_die (edict_t *self, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point)
{
	if (!self) return;

	self->takedamage = DAMAGE_NO;	// shooting it again doesn't do anything
	self->held_state = FOOD_SLICED;
	set_station_glow (self, RF_SHELL_GREEN);

	if (!attacker || !attacker->client) return;
	gi.centerprintf (attacker, "Sliced the %s!", ingredient_names[self->held_item]);
}


void board_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	// the board is empty: try to put food on it
	if (!self->held_item)
	{
		if (!other->client->held_item)
		{
			gi.centerprintf (other, "%s", self->message);
			return;
		}
		if (other->client->held_state != FOOD_RAW || !recipe_uses (other->client->held_item, FOOD_SLICED))
		{
			gi.centerprintf (other, "You can't slice %s", food_name (other->client->held_item, other->client->held_state));
			return;
		}

		self->held_item = other->client->held_item;
		self->held_state = FOOD_RAW;
		set_held_item (other, ING_NONE, FOOD_RAW);

		// copied from SP_func_explosive in g_misc.c
		self->health = SLICE_HEALTH;
		self->takedamage = DAMAGE_YES;
		self->pain = board_pain;
		self->die = board_die;
		self->enemy = other;

		set_station_glow (self, RF_SHELL_RED|RF_SHELL_GREEN);	// red + green = yellow
		return;
	}

	// the food isn't sliced yet
	if (self->held_state == FOOD_RAW)
		return;

	// the food is sliced
	take_food_out (self, other);
}


// STIR MINIGAME
// put food in the pot, then stay next to it until it's stirred
// the pot's think function runs once a second and stirs a little more each time the player is close enough
// yellow glow = waiting to be stirred, green glow = stirred
// the pot uses count = seconds of stirring left
#define STIR_TIME	5		// seconds the player has to stay next to the pot

// think function for the pot; runs once a second while there's food in it
void pot_think (edict_t *self)
{
	if (!self) return;
	if (!self->activator) return;

	self->nextthink = level.time + 1;

	// the Rebreather stirs twice as fast (see POWERUPS)
	if (self->activator->client && self->activator->client->breather_framenum > level.framenum)
		self->nextthink = level.time + 0.5;

	// the player has to be within melee distance (see range in g_ai.c), which means right next to the pot
	if (range (self, self->activator) != RANGE_MELEE)
		return;

	self->count--;
	if (self->count > 0)
	{
		// display progress as percentage
		gi.centerprintf (self->activator, "Stirring the %s... %i%%", ingredient_names[self->held_item], (STIR_TIME - self->count) * 100 / STIR_TIME);
		return;
	}

	// done stirring
	self->nextthink = 0;
	self->held_state = FOOD_STIRRED;
	set_station_glow (self, RF_SHELL_GREEN);
	gi.centerprintf (self->activator, "Stirred the %s!", ingredient_names[self->held_item]);
}


void pot_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	// the pot is empty: try to put food in
	if (!self->held_item)
	{
		if (!other->client->held_item)
		{
			gi.centerprintf (other, "%s", self->message);
			return;
		}
		if (other->client->held_state != FOOD_RAW || !recipe_uses (other->client->held_item, FOOD_STIRRED))
		{
			gi.centerprintf (other, "You can't stir %s", food_name (other->client->held_item, other->client->held_state));
			return;
		}

		self->held_item = other->client->held_item;
		self->held_state = FOOD_RAW;
		set_held_item (other, ING_NONE, FOOD_RAW);

		self->count = STIR_TIME;
		self->think = pot_think;
		self->nextthink = level.time + 1;

		self->activator = other;	// who has to stay next to it
		set_station_glow (self, RF_SHELL_RED|RF_SHELL_GREEN);	// red + green = yellow
		return;
	}

	// the food isn't stirred yet
	if (self->held_state == FOOD_RAW)
		return;

	// the food is stirred
	take_food_out (self, other);
}


// FLIP MINIGAME
// put food in the frying pan; once it's fried, the pan flips it into the air
// and the player has to catch it on its way down before it hits the floor
// yellow glow = frying
// the food in the air is its own entity, copied from Drop_Item in g_items.c, that uses these fields:
//   held_item = the food
//   activator = who to tell if it falls on the floor
#define FRY_TIME	2		// seconds until the pan flips the food

// the food hit the floor before the player caught it
// also its think function, in case it never lands
void flipped_food_lost (edict_t *self)
{
	if (!self) return;

	if (self->activator)
		gi.centerprintf (self->activator, "The %s fell on the floor!", food_name (self->held_item, FOOD_FLIPPED));

	G_FreeEdict (self);
}


// runs when the player touches the food, and when the food hits the floor or a wall (see SV_Impact in g_phys.c)
void flipped_food_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!self || !other) return;

	if (other->client)
	{
		// prevents insta-catching it
		if (self->velocity[2] > 0)
			return;

		if (other->client->held_item)
		{
			if (station_bumped (self))		// only say it once
				gi.centerprintf (other, "Your hands are full");
			return;
		}

		set_held_item (other, self->held_item, FOOD_FLIPPED);
		gi.centerprintf (other, "Caught the %s!", food_name (self->held_item, FOOD_FLIPPED));
		G_FreeEdict (self);
		return;
	}

	// plane is NULL when a monster walks into it (see G_TouchTriggers in g_utils.c)
	if (!plane) return;

	// same test as SV_Physics_Toss in g_phys.c
	if (plane->normal[2] <= 0.7)
		return;

	flipped_food_lost (self);
}


// think function for the pan: the food is fried, so flip it into the air
// copied from Drop_Item in g_items.c
void pan_flip (edict_t *self)
{
	edict_t	*food;
	vec3_t	angles;
	vec3_t	forward;

	if (!self) return;

	food = G_Spawn ();
	if (!food) return;

	food->classname = "flipped_food";
	food->held_item = self->held_item;
	food->activator = self->activator;
	food->s.renderfx = RF_GLOW;
	VectorSet (food->mins, -15, -15, -15);
	VectorSet (food->maxs, 15, 15, 15);
	gi.setmodel (food, "models/objects/gibs/sm_meat/tris.md2");	// a chunk of meat, from ThrowGib in g_misc.c
	food->solid = SOLID_TRIGGER;
	food->movetype = MOVETYPE_TOSS;
	food->touch = flipped_food_touch;
	VectorCopy (self->s.origin, food->s.origin);

	// 45 degrees to the pan's right (the player's left when facing the pan), toward the middle of the kitchen
	// turning right lowers the yaw
	VectorCopy (self->s.angles, angles);
	angles[YAW] -= 45;
	AngleVectors (angles, forward, NULL, NULL);
	VectorScale (forward, 100, food->velocity);
	food->velocity[2] = 600;

	// tumble through the air, copied from ThrowGib in g_misc.c
	food->avelocity[0] = random()*600;
	food->avelocity[1] = random()*600;
	food->avelocity[2] = random()*600;

	food->think = flipped_food_lost;	// in case it never lands
	food->nextthink = level.time + 5;

	gi.linkentity (food);

	// the pan is empty again
	self->held_item = ING_NONE;
	self->held_state = FOOD_RAW;
	set_station_glow (self, 0);
}


void pan_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	// the food is still frying
	if (self->held_item)
		return;

	// the pan is empty: try to put food in
	if (!other->client->held_item)
	{
		gi.centerprintf (other, "%s", self->message);
		return;
	}
	if (other->client->held_state != FOOD_RAW || !recipe_uses (other->client->held_item, FOOD_FLIPPED))
	{
		gi.centerprintf (other, "You can't fry %s", food_name (other->client->held_item, other->client->held_state));
		return;
	}

	self->held_item = other->client->held_item;
	self->held_state = FOOD_RAW;
	set_held_item (other, ING_NONE, FOOD_RAW);

	self->nextthink = level.time + FRY_TIME;
	self->think = pan_flip;

	self->activator = other;	// who to tell if it falls on the floor
	set_station_glow (self, RF_SHELL_RED|RF_SHELL_GREEN);	// red + green = yellow
}


// WASH MINIGAME
// serving or discarding a dish sends its plate to the sink, and the player bumps the sink to wash all of its dirty plates at once
// there are only NUM_PLATES plates, so the plate station runs out if the dirty ones don't get washed
// the sink uses count = dirty plates, and health = bumps left to wash them, counted down like trigger_counter_use in g_trigger.c
// yellow glow = dirty plates in the sink
#define NUM_PLATES	3		// how many plates the kitchen has
#define WASH_BUMPS	4		// bumps to wash the plates

// sends a plate to the sink
void add_dirty_plate (void)
{
	edict_t	*sink;

	sink = G_Find (NULL, FOFS(classname), "station_sink");
	if (!sink) return;

	sink->count++;
	sink->health = WASH_BUMPS;	// the new plate is all dirty, so the wash starts over
	set_station_glow (sink, RF_SHELL_RED|RF_SHELL_GREEN);	// red + green = yellow
}


// copied from trigger_counter_use in g_trigger.c
void sink_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	edict_t	*plate;

	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	// no dirty plates
	if (self->count == 0)
	{
		gi.centerprintf (other, "%s", self->message);
		return;
	}

	self->health--;

	if (self->health)
	{
		// display progress as percentage
		gi.centerprintf (other, "Washing the plates... %i%%", (WASH_BUMPS - self->health) * 100 / WASH_BUMPS);
		return;
	}

	// pur the clean plates back
	plate = G_Find (NULL, FOFS(classname), "station_plate");
	if (plate)
		plate->count += self->count;

	self->count = 0;
	set_station_glow (self, 0);
	gi.centerprintf (other, "Washed the plates!");
}


// CUSTOMERS
// one customer at a time stands beside the Serving Counter, waiting for one dish
// the next customer comes CUSTOMER_DELAY seconds after the order is served, or after the customer gives up waiting
// the Serving Counter's think function runs once a second to bring them in and count down their patience
// customers use these fields:
//   held_item = the dish they ordered
//   count = seconds of patience left
#define CUSTOMER_PATIENCE	60		// seconds a customer waits for their order
#define CUSTOMER_DELAY		3		// seconds between one customer leaving and the next one arriving
#define CUSTOMER_SPOT		72		// how far to the player's right of the Serving Counter the customer stands


// returns the customer, or NULL if there isn't one right now
edict_t *find_customer (void)
{
	return G_Find (NULL, FOFS(classname), "customer");
}


// shows the customer's order and how much patience they have left on the HUD
// G_SetStats in p_hud.c points STAT_ORDER at this configstring
void update_order (void)
{
	edict_t	*customer;

	customer = find_customer ();
	if (customer)
		gi.configstring (CS_ORDER, va ("%-13s%3i", ingredient_names[customer->held_item], customer->count));
	else
		gi.configstring (CS_ORDER, "");
}


// removes the customer
// effect copied from ClientDisconnect in p_client.c
void customer_leave (edict_t *customer)
{
	if (!customer) return;

	gi.WriteByte (svc_muzzleflash);
	gi.WriteShort (customer-g_edicts);
	gi.WriteByte (MZ_LOGOUT);
	gi.multicast (customer->s.origin, MULTICAST_PVS);

	G_FreeEdict (customer);
}


// brings in a customer
// copied from use_target_spawner in g_target.c
// does nothing if something is in the way
void spawn_customer (edict_t *self, int orderNo, int typeNo)
{
	edict_t	*customer;
	vec3_t	forward, right;
	vec3_t	offset;
	trace_t	tr;

	// types of customers
	static char* types[] = {"misc_insane", "monster_brain", "monster_chick"};

	if (!self) return;

	customer = G_Spawn ();
	if (!customer) return;

	customer->classname = types[typeNo];	// insane > brain > iron maiden > repeat
	customer->spawnflags = 16 | 32;			// Stand Ground + Always Stand (see m_insane.c), so it doesn't walk off or lie down

	// beside the Serving Counter, facing the same way as it
	// the counter faces the player, so its left is the player's right
	AngleVectors (self->s.angles, forward, right, NULL);
	VectorSet (offset, 0, -CUSTOMER_SPOT, 0);
	G_ProjectSource (self->s.origin, offset, forward, right, customer->s.origin);
	VectorCopy (self->s.angles, customer->s.angles);

	ED_CallSpawn (customer);
	if (!customer->inuse) return;
	// make the customer friendly
	customer->monsterinfo.aiflags |= AI_GOOD_GUY | AI_STAND_GROUND;
	customer->monsterinfo.dodge = NULL;

	// don't spawn inside the player (use_target_spawner calls KillBox here, which would kill them)
	// startsolid check copied from spawn_station
	tr = gi.trace (customer->s.origin, customer->mins, customer->maxs, customer->s.origin, customer, MASK_MONSTERSOLID);
	if (tr.startsolid)
	{
		G_FreeEdict (customer);
		return;
	}

	customer->classname = "customer";		// so find_customer can tell it apart from other monsters
	customer->takedamage = DAMAGE_NO;		// stray shots from the kitchen can't hurt it
	customer->held_item = recipes[orderNo].dish;
	customer->count = CUSTOMER_PATIENCE;
	customer->s.event = EV_PLAYER_TELEPORT;	// teleport effect, copied from respawn in p_client.c

	self->count = CUSTOMER_DELAY;	// how long to wait after this customer leaves
}


int orderNo = 0;
int typeNo = 0;
// think function for the Serving Counter, runs once a second
void counter_think (edict_t *self)
{
	edict_t	*customer;

	if (!self) return;

	self->nextthink = level.time + 1;

	customer = find_customer ();

	// nobody's waiting: count down, then bring in the next customer
	// self->count = seconds until the next customer
	// if something is in the way, spawn_customer tries again next second
	if (!customer)
	{
		self->count--;
		if (self->count <= 0) 
		{
			spawn_customer(self, orderNo, typeNo);
			orderNo++;
			typeNo++;

			// reset the order
			if (orderNo >= NUM_RECIPES) 
			{
				orderNo = 0;
			}
			if (typeNo >= 3)
			{
				typeNo = 0;
			}
		}
		update_order ();
		return;
	}

	// Invulnerability stops the customer's patience going down (see POWERUPS)
	if (self->activator && self->activator->client && self->activator->client->invincible_framenum > level.framenum)
		return;

	// the customer loses a second of patience
	customer->count--;
	if (customer->count <= 0)
	{
		customer_leave (customer);

		if (self->activator)
			gi.centerprintf (self->activator, "The customer gave up waiting!");
	}

	update_order ();
}


// gives the dish the player is holding to the customer, if it's what they ordered
void counter_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	edict_t			*customer;
	ingredient_t	dish;

	if (!self || !other) return;
	if (!other->client) return;
	if (!station_bumped (self)) return;

	dish = other->client->held_item;
	if (!dish)
	{
		gi.centerprintf (other, "%s", self->message);
		return;
	}
	if (dish < NUM_INGREDIENTS)
	{
		gi.centerprintf (other, "You can't serve %s", food_name (dish, other->client->held_state));
		return;
	}

	customer = find_customer ();
	if (!customer || customer->held_item != dish)
	{
		gi.centerprintf (other, "Nobody ordered this %s", ingredient_names[dish]);
		return;
	}

	gi.centerprintf (other, "Served the %s!", ingredient_names[dish]);
	set_held_item (other, ING_NONE, FOOD_RAW);
	add_dirty_plate ();
	drop_powerup (customer);

	customer_leave (customer);
	update_order ();

}


// POWERUPS
// each customer who gets their order drops the next powerup in the list
// picking one up switches it on straight away (see Pickup_Powerup in g_items.c), and it lasts its usual 30 seconds
//   Quad Damage = slicing is 4x faster (no code needed)
//   Invulnerability = the customer's patience stops going down (counter_think)
//   Environment Suit = food in the oven can't burn (oven_burn)
//   Rebreather = the oven cooks and the pot stirs twice as fast (oven_touch, pot_think)
//   Adrenaline = the customer's patience fills back up (refill_patience, called from Pickup_Adrenaline in g_items.c)
static char *powerups[] = {"item_quad", "item_invulnerability", "item_enviro", "item_breather", "item_adrenaline"};
#define NUM_POWERUPS	(int)(sizeof(powerups) / sizeof(powerups[0]))	// copied from NUM_RECIPES
int powerupNo = 0;

// the customer drops the next powerup, the same way a player drops an item
void drop_powerup (edict_t *customer)
{
	gitem_t	*item;
	edict_t	*dropped;

	if (!customer) return;

	item = FindItemByClassname (powerups[powerupNo]);

	// next powerup
	powerupNo++;
	if (powerupNo >= NUM_POWERUPS)
	{
		powerupNo = 0;
	}

	if (!item) return;
	dropped = Drop_Item (customer, item);
	if (!dropped) return;

	// copied from CanDamage in g_combat.c; dropping the item from the middle of the customer
	VectorAdd (customer->absmin, customer->absmax, dropped->s.origin);
	VectorScale (dropped->s.origin, 0.5, dropped->s.origin);
	gi.linkentity (dropped);
}


// Adrenaline: the customer's patience fills back up
void refill_patience (void)
{
	edict_t	*customer;

	customer = find_customer ();
	if (!customer) return;

	customer->count = CUSTOMER_PATIENCE;
	update_order ();
}


// returns NULL if there's no room for the station where it should go
edict_t *spawn_station (edict_t *ent, station_t *def)
{
	edict_t	*station;
	vec3_t	forward, right;
	vec3_t	v;
	vec3_t	offset;
	vec3_t	aisle;
	vec3_t	dir;
	vec3_t	end;
	trace_t	tr;

	if (!ent || !ent->client) return NULL;
	if (!def) return NULL;

	// same as spawn_guy_test: only use which way the player is turned, not up/down
	v[PITCH] = 0;
	v[YAW] = ent->client->v_angle[YAW];
	v[ROLL] = 0;
	AngleVectors (v, forward, right, NULL);

	station = G_Spawn ();
	if (!station) return NULL;

	station->classname = def->classname;
	station->message = def->name;
	station->svflags = SVF_MONSTER;
	station->solid = SOLID_BBOX;
	station->s.modelindex = gi.modelindex (def->model);
	VectorCopy (def->mins, station->mins);
	VectorCopy (def->maxs, station->maxs);
	station->touch = def->touch;

	// copied from SP_misc_insane in m_insane.c
	// without this, shooting it would run the monster AI on it (M_ReactToDamage in g_combat.c)
	// (which would break everything)
	station->monsterinfo.aiflags |= AI_GOOD_GUY;

	// put it beside the aisle, same as spawn_guy_test
	VectorSet (offset, def->forward, def->right, 0);
	G_ProjectSource (ent->s.origin, offset, forward, right, station->s.origin);

	// face the middle of the aisle
	// stations at the ends of the aisle (right = 0) are already in the middle of it, so they face the player instead
	if (def->right)
		VectorSet (offset, def->forward, 0, 0);
	else
		VectorSet (offset, 0, 0, 0);
	G_ProjectSource (ent->s.origin, offset, forward, right, aisle);
	VectorSubtract (aisle, station->s.origin, dir);
	vectoangles (dir, station->s.angles);

	// drop it to the floor
	// copied from M_droptofloor in g_monster.c, plus the startsolid check from droptofloor in g_items.c
	station->s.origin[2] += 1;
	VectorCopy (station->s.origin, end);
	end[2] -= 128;

	tr = gi.trace (station->s.origin, station->mins, station->maxs, end, station, MASK_MONSTERSOLID);
	// startsolid: it would be inside a wall, the player, or another station
	// fraction == 1: there's no floor under it
	if (tr.startsolid || tr.fraction == 1)
	{
		gi.cprintf (ent, PRINT_HIGH, "no room for the %s here\n", def->name);
		G_FreeEdict (station);
		return NULL;
	}

	VectorCopy (tr.endpos, station->s.origin);
	VectorCopy (station->s.origin, station->s.old_origin);

	gi.linkentity (station);
	return station;
}


// "startgame" command: builds the kitchen
void Cmd_StartGame_f (edict_t *ent)
{
	int		i;
	int		built;
	edict_t	*station;

	if (!ent || !ent->client) return;

	built = 0;
	for (i = 0; i < NUM_STATIONS; i++)
	{
		station = spawn_station (ent, &stations[i]);
		if (!station)
			continue;
		built++;

		if (!strcmp (station->classname, "station_plate"))
			station->count = NUM_PLATES;

		// the Serving Counter also brings in the customers
		if (!strcmp (station->classname, "station_counter"))
		{
			station->activator = ent;		// who to tell when the customer gives up
			station->think = counter_think;
			station->nextthink = level.time + 1;
		}
	}

	gi.cprintf (ent, PRINT_HIGH, "kitchen built: %i of %i stations\n", built, NUM_STATIONS);

	// Welcome screen
	gi.centerprintf(ent, "Welcome to Overquaked!\nPress F1 for instructions on how to play");
}
// OVERQUAKED END
