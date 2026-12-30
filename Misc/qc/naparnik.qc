/* ===========================================================================
   NAPARNIK.QC — дружественный NPC-напарник
   Модель и анимации: progs/soldier.kmd (KMD frame ranges, 60 FPS)
   Поведение: ходит/бегает за игроком, видит монстров, стреляет в них,
              не трогает игрока и других напарников.

   ---------------------------------------------------------------------------
   УСТАНОВКА
   ---------------------------------------------------------------------------
   1) В progs.src подключи kmd_anim.qc до grunt.qc, а naparnik.qc — после
      grunt.qc и weapons.qc (нужны army_kmd_anim / army_die1 / army_cdie1).

   2) Ниже оставлены старые $frame-метки QuakeC как точки входа для AI
      callbacks. Видимую KMD-анимацию выбирает army_kmd_anim по глобальным
      диапазонам модели, поэтому номера и FPS больше не зависят от количества
      перечисленных legacy $frame-меток.

   3) Прекэш: добавь  naparnik_precache ();  в функцию прекэша в world.qc
      (там же, где W_Precache). Без этого призыв напарника на ходу
      (naparnik_summon / impulse) упадёт с ошибкой
      "Precache can only be done during spawn".

   4) На карте: point entity с classname "naparnik".
      Ключ "angle" задаёт начальное направление взгляда.
   =========================================================================== */


/* ===========================================================================
   LEGACY $frame-МЕТКИ — оставлены для совместимости QC state callbacks
   =========================================================================== */

$cd /raid/quake/id1/models/soldier3
$origin 0 -6 24
$base base
$skin skin

$frame stand1 stand2 stand3 stand4 stand5 stand6 stand7 stand8

$frame death1 death2 death3 death4 death5 death6 death7 death8
$frame death9 death10

$frame deathc1 deathc2 deathc3 deathc4 deathc5 deathc6 deathc7 deathc8
$frame deathc9 deathc10 deathc11

$frame load1 load2 load3 load4 load5 load6 load7 load8 load9 load10 load11

$frame pain1 pain2 pain3 pain4 pain5 pain6

$frame painb1 painb2 painb3 painb4 painb5 painb6 painb7 painb8 painb9 painb10
$frame painb11 painb12 painb13 painb14

$frame painc1 painc2 painc3 painc4 painc5 painc6 painc7 painc8 painc9 painc10
$frame painc11 painc12 painc13

$frame run1 run2 run3 run4 run5 run6 run7 run8

$frame shoot1 shoot2 shoot3 shoot4 shoot5 shoot6 shoot7 shoot8 shoot9

$frame prowl_1 prowl_2 prowl_3 prowl_4 prowl_5 prowl_6 prowl_7 prowl_8
$frame prowl_9 prowl_10 prowl_11 prowl_12 prowl_13 prowl_14 prowl_15 prowl_16
$frame prowl_17 prowl_18 prowl_19 prowl_20 prowl_21 prowl_22 prowl_23 prowl_24

/* ========================= конец блока кадров ============================ */


/* ---------- внешние функции (soldier.qc) ---------- */
void(entity targ, entity inflictor, entity attacker, float damage) T_Damage;
void(float first, float frames, float loop) army_kmd_anim;
void()  army_die1;		// KMD-цепочки смерти из grunt.qc
void()  army_cdie1;


/* ===========================================================================
   НАСТРОЙКИ — крути под себя
   =========================================================================== */
#define NPC_HEALTH          200     // здоровье напарника

/* ---------- скины ---------- */
#define NPC_SKIN            2       // скин тела напарника (у monster_army 0/1)
#define NPC_HEAD_A          "progs/heads/h_infant.mdl"
#define NPC_HEAD_A_SKIN     0       // скин первой головы
#define NPC_HEAD_B          "progs/heads/h_icap.mdl"
#define NPC_HEAD_B_SKIN     1       // скин второй головы

#define NPC_PELLETS         1       // дробин в залпе (у ванильного солдата 4)
#define NPC_DAMAGE          30      // урон одной дробины
#define NPC_SPREAD          0.1     // разброс залпа (как у солдата)
#define NPC_FIRE_DELAY      0.3     // пауза между выстрелами, сек

#define NPC_SIGHT_RANGE     900     // радиус поиска врагов
#define NPC_SHOOT_RANGE     800     // с какого расстояния открываем огонь
#define NPC_KEEP_DIST       150     // ближе этого к врагу не подходим
#define NPC_ATTACK_APPROACH 250     // ближе этого к врагу уже не бежим

#define NPC_FOLLOW_DIST     110     // дистанция до игрока: ближе не подходим
#define NPC_FOLLOW_WALK     300     // дальше этого идём шагом (prowl)
#define NPC_WALK_SPEED      12      // юнитов за тик (0.1 сек) — ~120 юн/сек
#define NPC_RUN_SPEED       20      // ~200 юн/сек
#define NPC_YAW_SPEED       25      // скорость поворота, град/тик

// на сколько юнитов ищем пол впереди при спуске с высоты (0 = не спускаться)
#define NPC_MAX_DROP        512

#define NPC_TELEPORT_DIST   1500    // отстал сильнее — подтянуть к игроку (0 = выкл)

#define NPC_MODEL           "progs/soldier.kmd"
#define NPC_MINS            '-16 -16 -24'
#define NPC_MAXS            '16 16 40'


/* ===========================================================================
   ПРЕКЭШ И МЕЛОЧИ
   =========================================================================== */

float naparnik_precached;

void() naparnik_precache =
{
	if (naparnik_precached)
		return;
	naparnik_precached = TRUE;

	precache_model (NPC_MODEL);

	// головы (рандом при гороховом расстреле) — как у твоего monster_army
	precache_model ("progs/heads/h_infant.mdl");
	precache_model ("progs/heads/h_icap.mdl");

	// гибы
	precache_model ("progs/gib1.mdl");
	precache_model ("progs/gib2.mdl");
	precache_model ("progs/gib3.mdl");

	precache_sound ("drun/drun_death.wav");
	precache_sound ("drun/drun_idle1.wav");
	precache_sound ("drun/drun_idle2.wav");
	precache_sound ("drun/drun_pain1.wav");
	precache_sound ("drun/drun_pain2.wav");
	precache_sound ("drun/drun_shot.wav");
	precache_sound ("drun/drun_sight.wav");
	precache_sound ("player/udeath.wav");
};

// случайное число в диапазоне -1..1
float() npc_crandom =
{
	return 2 * (random() - 0.5);
};

// кровь (свой вариант, чтобы файл не зависел от weapons.qc)
void(vector org, vector vel, float dmg) npc_blood =
{
#ifdef __QW__
	WriteByte (MSG_MULTICAST, SVC_TEMPENTITY);
	WriteByte (MSG_MULTICAST, TE_BLOOD);
	WriteByte (MSG_MULTICAST, 1);
	WriteCoord (MSG_MULTICAST, org_x);
	WriteCoord (MSG_MULTICAST, org_y);
	WriteCoord (MSG_MULTICAST, org_z);
	multicast (org, MULTICAST_PVS);
#else
	particle (org, vel*0.1, 73, dmg*2);
#endif
};

// пуф в стену
void(vector org) npc_puff =
{
#ifdef __QW__
	WriteByte (MSG_MULTICAST, SVC_TEMPENTITY);
	WriteByte (MSG_MULTICAST, TE_GUNSHOT);
	WriteByte (MSG_MULTICAST, 1);
	WriteCoord (MSG_MULTICAST, org_x);
	WriteCoord (MSG_MULTICAST, org_y);
	WriteCoord (MSG_MULTICAST, org_z);
	multicast (org, MULTICAST_PVS);
#else
	WriteByte (MSG_BROADCAST, SVC_TEMPENTITY);
	WriteByte (MSG_BROADCAST, TE_GUNSHOT);
	WriteCoord (MSG_BROADCAST, org_x);
	WriteCoord (MSG_BROADCAST, org_y);
	WriteCoord (MSG_BROADCAST, org_z);
#endif
};

// есть ли прямая видимость до цели
float(entity e) npc_cansee =
{
	local vector spot1, spot2;

	spot1 = self.origin + self.view_ofs;
	spot2 = e.origin + e.view_ofs;

	traceline (spot1, spot2, TRUE, self);
	if (trace_fraction == 1.0)
		return TRUE;

	// у кого-то view_ofs может быть нулевым — проверим и в центр
	traceline (spot1, e.origin, TRUE, self);
	if (trace_fraction == 1.0)
		return TRUE;

	return FALSE;
};


/* ===========================================================================
   ВЫБОР ЦЕЛИ / ХОЗЯИНА
   =========================================================================== */

void() npc_update_owner =
{
	if (self.owner != world)
	{
		if (self.owner.classname == "player" && self.owner.health > 0)
			return;
	}
	self.owner = find (world, classname, "player");
};

// ищем ближайшего видимого монстра (не игрока, не другого напарника)
void() npc_update_enemy =
{
	local entity e, best;
	local float d, bestd;

	// старая цель сдохла — забываем
	if (self.enemy != world)
	{
		if (self.enemy.health <= 0)
			self.enemy = world;
	}

	bestd = NPC_SIGHT_RANGE;
	best = world;

	e = findradius (self.origin, NPC_SIGHT_RANGE);
	while (e != world)
	{
		if (e != self && e != self.owner && e.classname != "naparnik")
		{
			if (e.health > 0 && (e.flags & FL_MONSTER))
			{
				d = vlen (e.origin - self.origin);
				if (d < bestd && npc_cansee (e))
				{
					bestd = d;
					best = e;
				}
			}
		}
		e = e.chain;
	}

	if (best != world)
	{
		if (self.enemy != best)
			sound (self, CHAN_VOICE, "drun/drun_sight.wav", 1, ATTN_NORM);
		self.enemy = best;
	}
};


/* ===========================================================================
   ДВИЖЕНИЕ
   =========================================================================== */

// гасим остаточный горизонтальный импульс после приземления
// (сильный отброс от взрыва не трогаем)
void() npc_damp =
{
	if (vlen (self.velocity) < 300)
	{
		self.velocity_x = 0;
		self.velocity_y = 0;
	}
};

/*
=============
npc_step_down

walkmove (SV_movestep) умеет спускаться только на STEPSIZE = 18 юнитов,
поэтому с настоящего обрыва монстр упирается в край: движок отказывает
в шаге, если под точкой впереди нет пола в пределах 2*STEPSIZE.

Решение: если впереди действительно пол, но заметно ниже — снимаем
FL_ONGROUND и задаём горизонтальную скорость. SV_Physics_Step на
следующем кадре увидит, что мы не на земле, применит гравитацию и
FlyMove() со скоростью — напарник сойдёт с уступа и приземлится внизу.
=============
*/
float(vector dir, float dist) npc_step_down =
{
	local vector dest, end;
	local float drop;

	if (!NPC_MAX_DROP)
		return FALSE;

	// точка чуть впереди и выше уровня ног
	dest = self.origin + dir*dist*1.5;
	dest_z = dest_z + 8;

	// ищем пол под ней
	end = dest;
	end_z = end_z - NPC_MAX_DROP;

	// сначала ищем только мир (браши карты)
	traceline (dest, end, TRUE, self);

	// не нашли — проверяем brush-entity: платформы, двери, func_wall
	if (trace_fraction == 1.0)
		traceline (dest, end, FALSE, self);

	if (trace_fraction == 0)
		return FALSE;               // стартуем внутри стены
	if (trace_fraction == 1.0)
		return FALSE;               // внизу пустота — в яму не прыгаем
	if (trace_plane_normal_z < 0.7)
		return FALSE;               // это не пол, а скос или стена

	drop = self.origin_z - trace_endpos_z;
	if (drop < 20)
		return FALSE;               // не обрыв, а обычное препятствие

	// сходим вниз: дальше физика MOVETYPE_STEP делает всё сама
	self.flags = self.flags - (self.flags & FL_ONGROUND);
	self.flags = self.flags - (self.flags & FL_PARTIALGROUND);

	// dist — юнитов за тик 0.1 сек, переводим в юниты/сек
	self.velocity_x = dir_x * dist * 10;
	self.velocity_y = dir_y * dist * 10;

	return TRUE;
};

// шаг в сторону цели; при препятствии пробуем обойти, при обрыве — сойти вниз
float(entity goal, float dist) npc_move =
{
	local vector v, dir;
	local float yaw;

	if (goal == world)
		return FALSE;

	v = goal.origin - self.origin;
	v_z = 0;
	if (vlen (v) < 1)
		return TRUE;

	dir = normalize (v);
	yaw = vectoyaw (v);
	self.ideal_yaw = yaw;
	ChangeYaw ();

	if (walkmove (self.angles_y, dist))
	{
		npc_damp ();
		return TRUE;
	}
	if (walkmove (yaw + 45, dist))
	{
		npc_damp ();
		return TRUE;
	}
	if (walkmove (yaw - 45, dist))
	{
		npc_damp ();
		return TRUE;
	}
	if (walkmove (yaw + 90, dist))
	{
		npc_damp ();
		return TRUE;
	}
	if (walkmove (yaw - 90, dist))
	{
		npc_damp ();
		return TRUE;
	}

	// все шаги заблокированы — возможно, впереди уступ вниз
	if (npc_step_down (dir, dist))
		return TRUE;

	return FALSE;
};

// слишком отстали от игрока — подтягиваем, иначе он вечно плетётся сзади
void() npc_catchup =
{
	local vector spot;

	if (!NPC_TELEPORT_DIST)
		return;
	if (self.owner == world)
		return;
	if (vlen (self.owner.origin - self.origin) < NPC_TELEPORT_DIST)
		return;

	makevectors (self.owner.angles);

	// пробуем несколько точек вокруг игрока
	spot = self.owner.origin - v_forward*80;              spot_z = spot_z + 8;
	if (pointcontents (spot) == CONTENT_EMPTY) { setorigin (self, spot); droptofloor (); return; }

	spot = self.owner.origin - v_forward*80 + v_right*70; spot_z = spot_z + 8;
	if (pointcontents (spot) == CONTENT_EMPTY) { setorigin (self, spot); droptofloor (); return; }

	spot = self.owner.origin - v_forward*80 - v_right*70; spot_z = spot_z + 8;
	if (pointcontents (spot) == CONTENT_EMPTY) { setorigin (self, spot); droptofloor (); return; }

	spot = self.owner.origin + v_right*70;                spot_z = spot_z + 8;
	if (pointcontents (spot) == CONTENT_EMPTY) { setorigin (self, spot); droptofloor (); return; }

	spot = self.owner.origin - v_right*70;                spot_z = spot_z + 8;
	if (pointcontents (spot) == CONTENT_EMPTY) { setorigin (self, spot); droptofloor (); return; }
};


/* ===========================================================================
   ВЫСТРЕЛ — залп дробью, как у твоего army_fire, но своим хитсканом
   =========================================================================== */

// обработка попадания (trace_ent ещё жив от traceline в npc_fire)
void(vector org, vector dir) npc_hit =
{
	// своих не простреливаем
	if (trace_ent == self.owner)
		return;
	if (trace_ent.classname == "player")
		return;
	if (trace_ent.classname == "naparnik")
		return;

	if (trace_ent.takedamage)
	{
		npc_blood (org, dir*200, NPC_DAMAGE);
		trace_ent.deathtype = "shotgun";
		T_Damage (trace_ent, self, self, NPC_DAMAGE);
	}
	else
		npc_puff (org);
};

void() npc_fire =
{
	local vector src, dir, shot;
	local float i;

	if (self.enemy == world)
		return;

	makevectors (self.angles);

	src = self.origin + self.view_ofs;

	// цель чуть с упреждением, как army_fire считает по origin+view_ofs
	dir = self.enemy.origin + self.enemy.view_ofs - src;
	dir = normalize (dir);

	sound (self, CHAN_WEAPON, "drun/drun_shot.wav", 1, ATTN_NORM);
	self.effects = self.effects | EF_MUZZLEFLASH;
	self.attack_finished = time + NPC_FIRE_DELAY;

	i = 0;
	while (i < NPC_PELLETS)
	{
		shot = dir + npc_crandom()*NPC_SPREAD*v_right + npc_crandom()*NPC_SPREAD*v_up;
		shot = normalize (shot);

		traceline (src, src + shot*2048, FALSE, self);
		if (trace_fraction != 1.0)
			npc_hit (trace_endpos - shot*4, shot);

		i = i + 1;
	}
};

.entity npc_shot_owner;
void() npc_shot_timer;

void() npc_schedule_shot =
{
	local entity timer;
	timer = spawn();
	timer.npc_shot_owner = self;
	timer.think = npc_shot_timer;
	timer.nextthink = time + (1.0 / 60.0);
};

void() npc_shot_timer =
{
	local entity shooter;
	shooter = self.npc_shot_owner;
	remove (self);
	if (!shooter || shooter.health <= 0)
		return;
	self = shooter;
	npc_fire();
};


/* ===========================================================================
   СОСТОЯНИЯ: стоит / идёт / бежит / стреляет
   ВАЖНО: тик НИКОГДА не должен запускать «свой же» стартовый кадр —
   иначе бесконечная рекурсия. Переключение только в другое состояние.
   =========================================================================== */

// прототипы кадровых цепочек (обязательно до тиков: компилятор однопроходный)
void() npc_stand1;
void() npc_walk1;
void() npc_run1;
void() npc_shoot1;

// повернуться к врагу
void() npc_face_enemy =
{
	if (self.enemy == world)
		return;
	self.ideal_yaw = vectoyaw (self.enemy.origin - self.origin);
	ChangeYaw ();
};

// возвращает TRUE, если надо переходить в атаку
float() npc_want_shoot =
{
	if (self.enemy == world)
		return FALSE;
	if (time < self.attack_finished)
		return FALSE;
	if (vlen (self.enemy.origin - self.origin) > NPC_SHOOT_RANGE)
		return FALSE;
	if (!npc_cansee (self.enemy))
		return FALSE;
	return TRUE;
};

void() npc_stand_tick =
{
	local float d;

	if (self.health <= 0)
		return;

	npc_update_owner ();
	npc_update_enemy ();

	// --- есть враг ---
	if (self.enemy != world)
	{
		npc_face_enemy ();

		if (npc_want_shoot ())
		{
			npc_shoot1 ();
			return;
		}

		// стрелять нельзя — сближаемся
		if (vlen (self.enemy.origin - self.origin) > NPC_ATTACK_APPROACH)
		{
			npc_run1 ();
			return;
		}
		return;
	}

	// --- врага нет: держимся рядом с игроком ---
	npc_catchup ();
	if (self.owner == world)
		return;

	d = vlen (self.owner.origin - self.origin);
	if (d > NPC_FOLLOW_WALK)
	{
		npc_run1 ();
		return;
	}
	if (d > NPC_FOLLOW_DIST)
	{
		npc_walk1 ();
		return;
	}

	// стоим и смотрим на игрока
	self.ideal_yaw = vectoyaw (self.owner.origin - self.origin);
	ChangeYaw ();
};

void() npc_walk_tick =
{
	local float d;

	if (self.health <= 0)
		return;

	npc_update_owner ();
	npc_update_enemy ();

	if (self.enemy != world)
	{
		npc_face_enemy ();

		if (npc_want_shoot ())
		{
			npc_shoot1 ();
			return;
		}
		if (vlen (self.enemy.origin - self.origin) > NPC_ATTACK_APPROACH)
		{
			npc_run1 ();
			return;
		}
		return;
	}

	npc_catchup ();
	if (self.owner == world)
	{
		npc_stand1 ();
		return;
	}

	d = vlen (self.owner.origin - self.origin);
	if (d <= NPC_FOLLOW_DIST)
	{
		npc_stand1 ();
		return;
	}
	if (d > NPC_FOLLOW_WALK)
	{
		npc_run1 ();
		return;
	}

	npc_move (self.owner, NPC_WALK_SPEED);
};

void() npc_run_tick =
{
	local float d;

	if (self.health <= 0)
		return;

	npc_update_owner ();
	npc_update_enemy ();

	// --- есть враг: подходим на дистанцию выстрела ---
	if (self.enemy != world)
	{
		npc_face_enemy ();

		if (npc_want_shoot ())
		{
			npc_shoot1 ();
			return;
		}

		d = vlen (self.enemy.origin - self.origin);
		if (d > NPC_KEEP_DIST)
			npc_move (self.enemy, NPC_RUN_SPEED);
		return;
	}

	npc_catchup ();
	if (self.owner == world)
	{
		npc_stand1 ();
		return;
	}

	d = vlen (self.owner.origin - self.origin);
	if (d <= NPC_FOLLOW_DIST)
	{
		npc_stand1 ();
		return;
	}
	if (d <= NPC_FOLLOW_WALK)
	{
		npc_walk1 ();
		return;
	}

	npc_move (self.owner, NPC_RUN_SPEED);
};

// во время анимации выстрела только доворачиваемся
void() npc_shoot_tick =
{
	if (self.enemy != world)
		npc_face_enemy ();
};


/* ---------- АНИМАЦИЯ: стоит (stand1..stand8) ---------- */
void() npc_stand1 = [$stand1, npc_stand2]
{
	army_kmd_anim (1, 48, 1);
	npc_stand_tick ();
};
void() npc_stand2 = [$stand2, npc_stand3] {npc_stand_tick ();};
void() npc_stand3 = [$stand3, npc_stand4] {npc_stand_tick ();};
void() npc_stand4 = [$stand4, npc_stand5] {npc_stand_tick ();};
void() npc_stand5 = [$stand5, npc_stand6] {npc_stand_tick ();};
void() npc_stand6 = [$stand6, npc_stand7] {npc_stand_tick ();};
void() npc_stand7 = [$stand7, npc_stand8] {npc_stand_tick ();};
void() npc_stand8 = [$stand8, npc_stand1]
{
	// редкий «разговорный» звук на простое
	if (random() < 0.2)
		sound (self, CHAN_VOICE, "drun/drun_idle2.wav", 1, ATTN_IDLE);
	npc_stand_tick ();
};

/* ---------- АНИМАЦИЯ: ходьба (prowl_1..prowl_24) ---------- */
void() npc_walk1  = [$prowl_1,  npc_walk2 ]
{
	army_kmd_anim (468, 140, 1);
	npc_walk_tick ();
};
void() npc_walk2  = [$prowl_2,  npc_walk3 ] {npc_walk_tick ();};
void() npc_walk3  = [$prowl_3,  npc_walk4 ] {npc_walk_tick ();};
void() npc_walk4  = [$prowl_4,  npc_walk5 ] {npc_walk_tick ();};
void() npc_walk5  = [$prowl_5,  npc_walk6 ] {npc_walk_tick ();};
void() npc_walk6  = [$prowl_6,  npc_walk7 ] {npc_walk_tick ();};
void() npc_walk7  = [$prowl_7,  npc_walk8 ] {npc_walk_tick ();};
void() npc_walk8  = [$prowl_8,  npc_walk9 ] {npc_walk_tick ();};
void() npc_walk9  = [$prowl_9,  npc_walk10] {npc_walk_tick ();};
void() npc_walk10 = [$prowl_10, npc_walk11] {npc_walk_tick ();};
void() npc_walk11 = [$prowl_11, npc_walk12] {npc_walk_tick ();};
void() npc_walk12 = [$prowl_12, npc_walk13] {npc_walk_tick ();};
void() npc_walk13 = [$prowl_13, npc_walk14] {npc_walk_tick ();};
void() npc_walk14 = [$prowl_14, npc_walk15] {npc_walk_tick ();};
void() npc_walk15 = [$prowl_15, npc_walk16] {npc_walk_tick ();};
void() npc_walk16 = [$prowl_16, npc_walk17] {npc_walk_tick ();};
void() npc_walk17 = [$prowl_17, npc_walk18] {npc_walk_tick ();};
void() npc_walk18 = [$prowl_18, npc_walk19] {npc_walk_tick ();};
void() npc_walk19 = [$prowl_19, npc_walk20] {npc_walk_tick ();};
void() npc_walk20 = [$prowl_20, npc_walk21] {npc_walk_tick ();};
void() npc_walk21 = [$prowl_21, npc_walk22] {npc_walk_tick ();};
void() npc_walk22 = [$prowl_22, npc_walk23] {npc_walk_tick ();};
void() npc_walk23 = [$prowl_23, npc_walk24] {npc_walk_tick ();};
void() npc_walk24 = [$prowl_24, npc_walk1 ] {npc_walk_tick ();};

/* ---------- АНИМАЦИЯ: бег (run1..run8) ---------- */
void() npc_run1 = [$run1, npc_run2]
{
	army_kmd_anim (387, 49, 1);
	if (random() < 0.2)
		sound (self, CHAN_VOICE, "drun/drun_idle1.wav", 1, ATTN_IDLE);
	npc_run_tick ();
};
void() npc_run2 = [$run2, npc_run3] {npc_run_tick ();};
void() npc_run3 = [$run3, npc_run4] {npc_run_tick ();};
void() npc_run4 = [$run4, npc_run5] {npc_run_tick ();};
void() npc_run5 = [$run5, npc_run6] {npc_run_tick ();};
void() npc_run6 = [$run6, npc_run7] {npc_run_tick ();};
void() npc_run7 = [$run7, npc_run8] {npc_run_tick ();};
void() npc_run8 = [$run8, npc_run1] {npc_run_tick ();};

/* ---------- АНИМАЦИЯ: выстрел (KMD 436..467), огонь на кадре 437 ---------- */
void() npc_shoot1 = [$shoot1, npc_shoot2]
{
	/* Start KMD shoot at 436; the first bullet lands on displayed frame 437. */
	self.army_kmd_first = 0;
	army_kmd_anim (436, 32, 0);
	npc_schedule_shot ();
	npc_shoot_tick ();
};
void() npc_shoot2 = [$shoot2, npc_shoot3] {npc_shoot_tick ();};
void() npc_shoot3 = [$shoot3, npc_shoot4] {npc_shoot_tick ();};
void() npc_shoot4 = [$shoot4, npc_shoot5] {npc_shoot_tick ();};
void() npc_shoot5 = [$shoot5, npc_shoot6]
{
	npc_shoot_tick ();
};
void() npc_shoot6 = [$shoot6, npc_shoot7] {npc_shoot_tick ();};
void() npc_shoot7 = [$shoot7, npc_shoot8] {npc_shoot_tick ();};
void() npc_shoot8 = [$shoot8, npc_shoot9] {npc_shoot_tick ();};
void() npc_shoot9 = [$shoot9, npc_run1  ] {npc_shoot_tick ();};

/* ---------- АНИМАЦИЯ: боль (pain1..pain6) ---------- */
void() npc_pain1 = [$pain1, npc_pain2]
{
	army_kmd_anim (234, 31, 0);
};
void() npc_pain2 = [$pain2, npc_pain3] {};
void() npc_pain3 = [$pain3, npc_pain4] {};
void() npc_pain4 = [$pain4, npc_pain5] {};
void() npc_pain5 = [$pain5, npc_pain6] {};
void() npc_pain6 = [$pain6, npc_stand1] {};


/* ===========================================================================
   РАНЕНИЕ / СМЕРТЬ
   =========================================================================== */

// сигнатура как у твоего army_pain: (entity attacker, float damage)
void(entity attacker, float damage) npc_pain =
{
	// игрок нас не ранит — отменяем урон
	if (attacker == self.owner)
	{
		self.health = self.health + damage;
		return;
	}
	if (attacker != world && (attacker.flags & FL_CLIENT))
	{
		self.health = self.health + damage;
		return;
	}

	if (self.pain_finished > time)
		return;
	if (self.health <= 0)
		return;

	self.pain_finished = time + 1;

	// злимся в ответ на монстра
	if (attacker != world && attacker != self && (attacker.flags & FL_MONSTER))
		self.enemy = attacker;

	if (random() < 0.5)
		sound (self, CHAN_VOICE, "drun/drun_pain1.wav", 1, ATTN_NORM);
	else
		sound (self, CHAN_VOICE, "drun/drun_pain2.wav", 1, ATTN_NORM);

	npc_pain1 ();
};

/*
=============
npc_throw_head

Свой вариант ThrowHead: стандартный builtin не даёт задать скин голове
(он либо копирует скин тела, либо всегда 0). Здесь скин задаётся явно.
=============
*/
void(string headmdl, float headskin, float dm) npc_throw_head =
{
	local vector vel, org;
	local entity new;

	// скорость разлёта — как у ванильных гибов
	vel_x = 100 * npc_crandom ();
	vel_y = 100 * npc_crandom ();
	vel_z = 200 + 100 * npc_crandom ();

	if (dm < -50)                 // чем сильнее переборщили, тем дальше летит
		vel = vel * 1.5;

	// стартовая точка — примерно там, где голова
	org = self.origin + self.view_ofs;
	org_x = org_x + npc_crandom () * 6;
	org_y = org_y + npc_crandom () * 6;

	new = spawn ();
	new.classname = "gib";
	new.movetype = MOVETYPE_BOUNCE;
	new.solid = SOLID_NOT;
	new.skin = headskin;          // ← нужный скин головы
	new.frame = 0;
	new.flags = 0;
	new.angles = self.angles;
	new.velocity = vel;
	new.avelocity_x = random () * 600;
	new.avelocity_y = random () * 600;
	new.avelocity_z = random () * 600;
	new.think = SUB_Remove;
	new.nextthink = time + 10 + random () * 10;

	setmodel (new, headmdl);
	setsize (new, '0 0 0', '0 0 0');
	setorigin (new, org);
};

void() npc_die =
{
	// T_Damage уже увеличил killed_monsters (у нас флаг FL_MONSTER),
	// компенсируем, чтобы статистика уровня не врала
	killed_monsters = killed_monsters - 1;

	self.takedamage = DAMAGE_NO;
	self.flags = self.flags - (self.flags & FL_MONSTER);
	self.enemy = world;
	self.attack_finished = 0;

	// сильно переборщили — разлетается на куски
	if (self.health < -35)
	{
		sound (self, CHAN_VOICE, "player/udeath.wav", 1, ATTN_NORM);

		// рандомная голова со своим скином
		if (random() < 0.5)
			npc_throw_head (NPC_HEAD_A, NPC_HEAD_A_SKIN, self.health);
		else
			npc_throw_head (NPC_HEAD_B, NPC_HEAD_B_SKIN, self.health);

		ThrowGib ("progs/gib1.mdl", self.health);
		ThrowGib ("progs/gib2.mdl", self.health);
		ThrowGib ("progs/gib3.mdl", self.health);

		remove (self);
		return;
	}

	// обычная смерть — твои же цепочки army_die1 / army_cdie1
	// (там же SOLID_NOT и DropBackpack с дробью)
	sound (self, CHAN_VOICE, "drun/drun_death.wav", 1, ATTN_NORM);
	if (random() < 0.5)
		army_die1 ();
	else
		army_cdie1 ();
};


/* ===========================================================================
   СПАВН — classname "naparnik"
   =========================================================================== */

void() naparnik =
{
	naparnik_precache ();

	self.classname = "naparnik";

	self.solid = SOLID_SLIDEBOX;
	self.movetype = MOVETYPE_STEP;

	setmodel (self, NPC_MODEL);

	// скин напарника (у monster_army 0/1 — напарник отличается)
	self.skin = NPC_SKIN;

	setsize (self, NPC_MINS, NPC_MAXS);

	self.health = NPC_HEALTH;
	self.max_health = NPC_HEALTH;
	self.view_ofs = '0 0 22';
	self.yaw_speed = NPC_YAW_SPEED;
	self.takedamage = DAMAGE_AIM;

	self.flags = self.flags | FL_MONSTER;
	self.flags = self.flags - (self.flags & FL_NOTARGET);

	self.enemy = world;
	self.oldenemy = world;
	self.goalentity = world;
	self.movetarget = world;
	self.owner = world;
	self.attack_finished = 0;
	self.pain_finished = 0;
	self.ideal_yaw = self.angles_y;

	// стейты — на случай, если кто-то дёргает их извне
	self.th_stand = npc_stand1;
	self.th_walk  = npc_walk1;
	self.th_run   = npc_run1;
	self.th_pain  = npc_pain;
	self.th_die   = npc_die;

	// чуть приподнимаем и ставим на пол
	self.origin_z = self.origin_z + 1;
	droptofloor ();

	self.think = npc_stand1;
	self.nextthink = time + 0.1 + random()*0.1;
};


/* ===========================================================================
   ПРИЗЫВ ДЛЯ ТЕСТА: напарник прямо перед игроком
   ---------------------------------------------------------------------------
   В ImpulseCommands (weapons.qc / client.qc) добавь, например:

       case 105: naparnik_summon (); break;

   У тебя там self.impulse = 0; стоит РАНЬШЕ проверки
   if (self.impulse == 104) — из-за этого импульс 104 не работает,
   перенеси обнуление в самый конец функции.
   Модели должны быть закешированы заранее — см. naparnik_precache().
   =========================================================================== */

void() naparnik_summon =
{
	local vector   spot;
	local entity   oldself, n;

	makevectors (self.v_angle);

	spot = self.origin + v_forward*90;
	spot_z = spot_z + 8;

	n = spawn ();
	setorigin (n, spot);
	n.angles = self.angles;
	n.angles_x = 0;

	oldself = self;
	self = n;
	naparnik ();
	self = oldself;

	n.owner = oldself;
};
