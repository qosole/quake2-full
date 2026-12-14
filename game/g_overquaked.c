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
	{"station_board",	"Cutting Board",	"models/monsters/berserk/tris.md2",		{-16, -16, -24}, {16, 16, 32},	58,		-154,	station_touch},
	{"station_oven",	"Oven",				"models/monsters/gladiatr/tris.md2",	{-32, -32, -24}, {32, 32, 64},	-58,	-154,	oven_touch},
	{"station_pot",		"Pot",				"models/monsters/tank/tris.md2",		{-32, -32, -16}, {32, 32, 72},	-173,	-154,	station_touch},

	// right counter, front to back
	{"station_plate",	"Plate",			"models/monsters/soldier/tris.md2",		{-16, -16, -24}, {16, 16, 32},	86,		154,	station_touch},
	{"station_sink",	"Sink",				"models/monsters/flipper/tris.md2",		{-16, -16, 0}, {16, 16, 32},	0,		154,	station_touch},
	{"station_pan",		"Frying Pan",		"models/monsters/gunner/tris.md2",		{-16, -16, -24}, {16, 16, 32},	-86,	154,	station_touch},

	// ends of the aisle, directly in front of and behind the player, close to the walls at the q2dm1 spawn point
	{"station_counter",	"Serving Counter",	"models/monsters/infantry/tris.md2",	{-16, -16, -24}, {16, 16, 32},	256,	0,		station_touch},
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
	"Rice"
};

// must be in the same order as foodstate_t in g_local.h
static char *state_names[] =
{
	"",
	"Sliced ",
	"Cooked ",
	"Stirred ",
	"Flipped ",
	"Burnt "
};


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

	// don't replace food that's already been prepared
	if (other->client->held_state != FOOD_RAW)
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


// COOK MINIGAME
// put raw meat in the oven, wait for it to cook, and take it out before it burns
// yellow glow = cooking, green glow = cooked, red glow = burnt
#define OVEN_COOK_TIME	8		// seconds until the food is cooked
#define OVEN_BURN_TIME	6		// seconds after that until it burns

// think function: the food was left in the oven for too long
void oven_burn (edict_t *self)
{
	if (!self) return;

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

	// the food is cooked or burnt: try to take it out
	if (other->client->held_item)
	{
		gi.centerprintf (other, "Your hands are full");
		return;
	}

	set_held_item (other, self->held_item, self->held_state);
	gi.centerprintf (other, "%s", food_name (self->held_item, self->held_state));

	self->held_item = ING_NONE;
	self->held_state = FOOD_RAW;
	self->nextthink = 0;	// cancel the burn timer
	set_station_glow (self, 0);
}


// generalized from spawn_guy_test in g_cmds.c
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

	if (!ent || !ent->client) return;

	built = 0;
	for (i = 0; i < NUM_STATIONS; i++)
	{
		if (spawn_station (ent, &stations[i]))
			built++;
	}

	gi.cprintf (ent, PRINT_HIGH, "kitchen built: %i of %i stations\n", built, NUM_STATIONS);
}
// OVERQUAKED END
