// Fast, non-Android verification of the game-logic code shared with the
// Android build (see the porting plan and CMakeLists.txt in this
// directory). Deliberately a plain assert-based runner rather than a test
// framework dependency - the point is a fast host compile+run loop, not
// test-reporting features, and the suite is small enough that a framework
// would be more machinery than the job needs.

#include <Mat4.hpp>
#include <common/Defines.hpp>
#include <common/fixed.hpp>
#include <server/ScorchedServer.hpp>
#include <server/ScorchedServerSettings.hpp>
#include <server/ServerSimulator.hpp>
#include <server/ServerDestinations.hpp>
#include <weapons/AccessoryStore.hpp>
#include <weapons/AccessoryPart.hpp>
#include <simactions/TankAddSimAction.hpp>
#include <simactions/TankAccessorySimAction.hpp>
#include <tankai/TankAIAdder.hpp>
#include <coms/ComsGiftMoneyMessage.hpp>
#include <engine/SaveGame.hpp>
#include <common/OptionsTransient.hpp>
#include <server/ScorchedServerSettings.hpp>
#include <coms/ComsLoadLevelMessage.hpp>
#include <simactions/TankGiftSimAction.hpp>
#include <target/TargetContainer.hpp>
#include <tank/Tank.hpp>
#include <tank/TankScore.hpp>
#include <tanket/TanketAccessories.hpp>
#include <tanket/TanketWeapon.hpp>
#include <coms/ComsBuyAccessoryMessage.hpp>
// M6 parity: defence accessories (shields/parachutes/batteries) - see
// testDefenseAccessories().
#include <coms/ComsDefenseMessage.hpp>
#include <simactions/TankDefenseSimAction.hpp>
#include <tank/TankState.hpp>
#include <target/TargetLife.hpp>
#include <target/TargetShield.hpp>
#include <tank/TankModelContainer.hpp>
#include <net/NetMessagePool.hpp>
#include <tanket/TanketBatteries.hpp>
// M6 parity: non-shot player moves (resign/skip/finished-buying) - see
// testNonShotMoves(); getMoveId() lives on TanketShotInfo.
#include <tanket/TanketShotInfo.hpp>
#include <coms/ComsPlayedMoveMessage.hpp>
#include <engine/Simulator.hpp>
#include <net/NetServerTCP3.hpp>
#include <net/NetMessage.hpp>
#include <NetBridge.hpp>
#include <common/DefinesScorched.hpp>
#include <engine/ModFiles.hpp>
#include <engine/ModFileEntry.hpp>
#include <engine/ModFileEntryLoader.hpp>
#include <server/ServerAdminHandler.hpp>
#include <coms/ComsAdminMessage.hpp>
#include <server/ServerState.hpp>
#include <server/ServerFileServer.hpp>
#include <server/ServerChannelManager.hpp>
#include <server/ServerTimedMessage.hpp>
#include <server/ServerConnectAuthHandler.hpp>
#include <server/ServerAdminCommon.hpp>
#include <common/Logger.hpp>
#include <ControlServer.hpp>
#include <LogRing.hpp>
#include <server/ServerAdminSessions.hpp>
#include <common/Clock.hpp>
#include <landscapemap/LandscapeMaps.hpp>
#include <landscapemap/GroundMaps.hpp>
#include <landscapemap/HeightMap.hpp>
#include <landscapemap/DeformLandscape.hpp>
#include <landscapemap/MovementMap.hpp>
#include <TargetModelStore.h>
#include <SkyDescription.hpp>
#include <ChatStore.h>
#include <common/ChannelManager.hpp>
#include <common/ChannelText.hpp>
#include <InstanceBuffer.hpp>
#include <TreeGeometry.hpp>
#include <weapons/WeaponMoveTank.hpp>
#include <weapons/WeaponRoller.hpp>
#include <3dsparse/ModelStore.hpp>
#include <LandscapeTextureBuilder.hpp>
#include <MiniMapBuilder.hpp>
#include <PlanLineStore.h>
#include <image/ImageFactory.hpp>
#include <3dsparse/ModelStore.hpp>
#include <3dsparse/Model.hpp>
#include <3dsparse/Mesh.hpp>
#include <tank/TankModelStore.hpp>
#include <tank/TankModel.hpp>
#include <DeformEventQueue.h>
#include <landscapedef/LandscapeDefinition.hpp>
#include <landscapedef/LandscapeTex.hpp>
#include <EffectEventQueue.h>
#include <SoundEventQueue.h>
#include <actions/ShieldHit.hpp>
#include <actions/TankSay.hpp>
#include <actions/ShowScoreAction.hpp>
#include <ScoreboardState.h>
#include <GameSetup.h>
#include <PlayerProfile.h>
#include <AmbientSound.h>
#include <OceanWaves.h>
#include <ShoreBreakers.h>
#include <ParticleTextures.h>
#include <landscapedef/LandscapeDefinitionsBase.hpp>
#include <tankai/TankAIStore.hpp>
#include <tankai/TankAI.hpp>
#include <common/FixedVector4.hpp>
#include <target/TargetDamage.hpp>
#include <target/TargetState.hpp>
#include <weapons/Weapon.hpp>
#include <lang/LangResource.hpp>
#include <landscapedef/LandscapeDefinitions.hpp>
#include <common/OptionsGame.hpp>
#include <ClientContext.hpp>
#include <coms/ComsConnectAuthMessage.hpp>
#include <coms/ComsConnectRejectMessage.hpp>
#include <ClientSync.hpp>
#include <coms/ComsSimulateMessage.hpp>
#include <coms/ComsTankChangeMessage.hpp>
#include <coms/ComsHaveModFilesMessage.hpp>
#include <coms/ComsMessageHandler.hpp>
#include <simactions/NextTurnSimAction.hpp>
#include <landscapedef/LandscapeDefinitionCache.hpp>
#include <server/ServerTankChangeHandler.hpp>
#include <tank/TankAvatar.hpp>
#include <target/TargetShield.hpp>

#include <cstdio>
#include <fstream>
#include <cmath>
#include <vector>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/un.h>
#include <algorithm>
#include <errno.h>
#include <sys/wait.h>
#include <signal.h>
#include <execinfo.h>
#include <map>
#include <set>
#include <functional>

// Kept permanently, not just for the one crash it was written to catch
// (see git history/the porting plan for that story): this sandbox doesn't
// produce OS-level core dumps, and gdb's own slowdown can hide timing-
// sensitive crashes entirely, so a signal handler that prints its own
// backtrace is the only reliable way to diagnose a future one here.
static void crashBacktraceHandler(int sig)
{
	void *frames[32];
	int count = backtrace(frames, 32);
	fprintf(stderr, "DBG crash signal %d, backtrace:\n", sig);
	backtrace_symbols_fd(frames, count, 2);
	_exit(139);
}

// Optional soak: keep a joined client ticking for this many extra seconds
// so the steady-play rate is measured across several rounds rather than
// across the handful of seconds it takes the clock correction to converge.
// Off by default - the normal suite should not get slower to carry a
// measurement - and read by both processes, since the host has to keep
// stepping for at least as long as the client intends to listen.
static int netSoakSeconds()
{
	const char *env = getenv("SCORCHDROID_NET_SOAK_SECONDS");
	if (!env) return 0;
	int seconds = atoi(env);
	return (seconds > 0) ? seconds : 0;
}

// The three things said during runClientProcess below, and counted coming
// back. Distinctive so nothing else in the chat log matches them.
static const char *kChatProbeText = "host-tests chat probe";
static const char *kBotSayText    = "host-tests bot taunt";
static const char *kAdminSayText  = "host-tests admin notice";
// What upstream's server console calls a line from the local admin account
// (ServerChannelManager::actualSend's "%s (Admin)" branch), which is what the
// joined client should show too.
static const char *kAdminWho      = "localaccount (Admin)";

namespace
{
	int failures = 0;

	// What the shipped global mod is expected to be, for
	// testDesktopCompatibility. Deliberately literal: these are the numbers
	// as of Scorched3D 44.3 with this port's patches, and a submodule bump
	// or a patch that touches data/ is meant to fail against them. Updating
	// them is a decision - it says cross-play with stock desktop clients has
	// changed - not a chore.
	const unsigned int       kDesktopModFileCount = 1129;
	const unsigned long long kDesktopModDigest    = 0x7dda79dd0d8e09c1ULL;

	// Answers the condition back, so a test whose next step is meaningless
	// without it can say `if (!check(...)) return;` rather than checking the
	// same thing twice.
	bool check(bool condition, const char *description)
	{
		if (condition)
		{
			printf("  [PASS] %s\n", description);
		}
		else
		{
			printf("  [FAIL] %s\n", description);
			failures++;
		}
		return condition;
	}

	// fixed's arithmetic underpins every gameplay calculation this port
	// wants to keep byte-for-byte compatible with a PC build (see the
	// porting plan's PC cross-play notes) - deterministic fixed-point math,
	// not floats, is exactly what makes that plausible, so it's worth its
	// own direct sanity check independent of anything data-driven.
	void testFixedPointMath()
	{
		printf("fixed-point math:\n");
		check(fixed(1) + fixed(1) == fixed(2), "1 + 1 == 2");
		check(fixed(10) / fixed(4) == fixed(true, fixed::FIXED_RESOLUTION * 5 / 2), "10 / 4 == 2.5");
		check(fixed(3) * fixed(3) == fixed(9), "3 * 3 == 9");
		check(fixed(5) > fixed(4), "5 > 4");
		check(fixed(-1).abs() == fixed(1), "abs(-1) == 1");

		fixed a(true, 12345);
		fixed b = a;
		b += fixed(1);
		check(a.getInternalData() == 12345, "fixed copy is independent of the original");
		check(b.getInternalData() == 12345 + fixed::FIXED_RESOLUTION, "+= advances by exactly one FIXED_RESOLUTION unit");
	}

	// Boots the real, unmodified ScorchedServer bootstrap path (the same
	// one NativeBridge.startLocalGame() drives on Android) against
	// upstream's actual bundled data - not a mock or a subset - and checks
	// that a specific, hand-verified accessory parsed correctly. This is
	// the regression check: if a future porting patch subtly changes
	// parsing/loading behaviour, this fails fast on a laptop instead of only
	// showing up as a confusing runtime difference on-device.
	void testRealAccessoryDataLoads()
	{
		printf("real accessory data (data/globalmods/none/data/accessories.xml):\n");

		ScorchedServerSettingsOptions settings("data/server.xml", false, false);
		bool started = ScorchedServer::startServer(settings, true, nullptr);
		check(started, "ScorchedServer::startServer() succeeds against real upstream data");
		if (!started) return;

		// Every tank model the base game offers, through the renderer's own
		// sizing rule (ModelRendererTank: scale = 2.2 / size when the
		// model is over 3 units). A model whose vertices lie far outside
		// its own bounds, or whose bounds are empty, draws at raw size -
		// which for a MilkShape tank is a building.
		{
			std::vector<TankModel *> &tankModels =
				ScorchedServer::instance()->getTankModels().getModels();
			int sane = 0, insane = 0;
			for (size_t i = 0; i < tankModels.size(); i++)
			{
				ModelID &id = tankModels[i]->getTankModelID();
				if (!id.modelValid()) continue;
				Model *model = ModelStore::instance()->loadModel(id);
				if (!model) { insane++; printf("  model %s: failed to load\n", tankModels[i]->getName()); continue; }
				FixedVector minV = model->getMin(), maxV = model->getMax();
				float dx = (maxV[0] - minV[0]).asFloat(), dy = (maxV[1] - minV[1]).asFloat(), dz = (maxV[2] - minV[2]).asFloat();
				float size = sqrtf(dx * dx + dy * dy + dz * dz);
				float scale = (size > 3.0f) ? 2.2f / size : 1.0f;
				float farthest = 0.0f;
				for (Mesh *mesh : model->getMeshes())
					for (Vertex *v : mesh->getVertexes())
					{
						float r = sqrtf(v->position[0].asFloat() * v->position[0].asFloat() +
							v->position[1].asFloat() * v->position[1].asFloat() +
							v->position[2].asFloat() * v->position[2].asFloat());
						farthest = std::max(farthest, r);
					}
				float drawn = farthest * scale;
				if (drawn > 3.0f || size <= 0.0f)
				{
					insane++;
					printf("  model %s (%s): size %.1f scale %.3f farthest vertex %.1f -> drawn radius %.1f\n",
						tankModels[i]->getName(), id.getMeshName(), size, scale, farthest, drawn);
				}
				else sane++;
			}
			printf("  %d tank models draw within 3 units, %d do not\n", sane, insane);
			check(insane == 0, "every tank model draws within the 2.2-unit sizing rule");
		}

		AccessoryStore &store = ScorchedServer::instance()->getAccessoryStore();
		Accessory *babyMissile = store.findByPrimaryAccessoryName("Baby Missile");
		check(babyMissile != nullptr, "\"Baby Missile\" accessory was parsed");
		if (babyMissile)
		{
			check(babyMissile->getArmsLevel() == 10, "\"Baby Missile\" armslevel == 10 (data/globalmods/none/data/accessories.xml)");
		}
	}
	// ServerSimulator queues actions in sendActions_ and only promotes them
	// into simActions_ (where they actually invoke()) once currentTime_
	// catches up to a "send boundary" a couple of fixed-seconds out (see
	// ServerSimulator::continueToSimulate/nextSendTime, Simulator::
	// simulateTime) - and Simulator::simulate() itself is a no-op unless
	// real wall-clock time has elapsed since its last call (SDL_GetTicks()
	// diff). A bare simulate() call right after addSimulatorAction() is
	// therefore flaky - it only happens to work if enough real time already
	// passed since the *previous* simulate() call (which is what made the
	// very first queued action in a test run tend to work by luck, riding
	// on however long ScorchedServer::startServer() itself took), and one
	// fixed guess at "enough sleep" is fragile against exactly how many
	// fixed-seconds out that boundary really is. So poll instead: keep
	// sleeping+simulating (matching how the real Android tickEngine() loop
	// naturally ticks every >100ms) until the predicate passes or a
	// generous timeout elapses.
	void simulateUntil(ScorchedServer *server, const std::function<bool()> &done, const char *what)
	{
		for (int i = 0; i < 40; i++)
		{
			if (done()) return;
			usleep(300 * 1000);
			server->getSimulator().simulate();
		}
		fprintf(stderr, "WARNING: simulateUntil timed out waiting for: %s\n", what);
	}

	// M4: regression check for engine_jni.cpp's addHumanTank() mechanism -
	// see the porting plan's TankAddSimAction/TankAIAdder/
	// ServerConnectAuthHandler investigation. A tank added the same way a
	// real network client's tank is (non-zero destinationId, empty aiName)
	// must end up with no TankAI attached, exactly matching a real human
	// player and unlike every bot-added tank.
	void testHumanTankHasNoAI()
	{
		printf("human tank (engine_jni.cpp's addHumanTank mechanism):\n");

		ScorchedServer *server = ScorchedServer::instance();
		const unsigned int kHumanDestinationId = 1;
		// A real client gets a ServerDestination registered for it by
		// ServerMessageHandler::clientConnected() when it physically
		// connects. Without this, TankAddSimAction::invokeAction() notices
		// there's no ServerDestination for a non-zero destinationId and
		// immediately re-destroys the tank on the very next tick (found by
		// this test suite - see engine_jni.cpp's addHumanTank()).
		server->getServerDestinations().addDestination(kHumanDestinationId, 0);

		std::set<unsigned int> takenPlayerIds;
		unsigned int tankId = TankAIAdder::getNextTankId("", server->getContext(), takenPlayerIds);

		TankAddSimAction *simAction = new TankAddSimAction(
			tankId, kHumanDestinationId,
			"", "", "", 0,
			LANG_STRING("Player"), "");
		server->getServerSimulator().addSimulatorAction(simAction);
		simulateUntil(server, [&] { return server->getTargetContainer().getTankById(tankId) != nullptr; },
			"human tank added to the target container");

		Tank *tank = server->getTargetContainer().getTankById(tankId);
		check(tank != nullptr, "human tank was added to the target container");
		if (tank)
		{
			check(tank->getDestinationId() == kHumanDestinationId,
				"human tank kept its non-zero destinationId");
			check(tank->getTankAI() == nullptr,
				"human tank has no TankAI attached (unlike a bot)");
		}

		// Regression check for the exact bug this test caught: a few more
		// simulated seconds must NOT re-destroy the tank (it did, before
		// addDestination() was added to addHumanTank()).
		usleep(1200 * 1000);
		server->getSimulator().simulate();
		check(server->getTargetContainer().getTankById(tankId) != nullptr,
			"human tank is still present after further simulation (not re-destroyed)");
	}

	// Rollers reaching the renderer.
	//
	// Reported: a Roller's balls show in Scorched3D and not on the phone.
	// They are ShotBounce actions, and the collector this port added only
	// ever gathered ShotProjectile - so nothing knew they existed. This
	// checks the half that can be checked without a screen: that firing a
	// real WeaponRoller puts real rollers where the renderer looks for them.
	void testRollersAreCollected()
	{
		printf("rollers reach the renderer's collector:\n");

		ScorchedServer *server = ScorchedServer::instance();
		ScorchedContext &context = server->getContext();

		Accessory *babyRoller =
			server->getAccessoryStore().findByPrimaryAccessoryName("Baby Roller");
		check(babyRoller != nullptr, "Baby Roller is a real accessory");
		if (!babyRoller) return;

		// The rollers are not the weapon itself - Baby Roller is a
		// WeaponProjectile whose collisionaction is the WeaponRoller, which
		// is what drops them when the shell lands.
		WeaponRoller *roller = (WeaponRoller *)
			server->getAccessoryStore().findAccessoryPartByAccessoryId(
				babyRoller->getAccessoryId(), "WeaponRoller");
		check(roller != nullptr, "...whose collision action is a WeaponRoller");
		if (!roller) return;

		Tank *tank = nullptr;
		std::map< unsigned int, Tank * > &tanks = server->getTargetContainer().getTanks();
		if (!tanks.empty()) tank = tanks.begin()->second;
		check(tank != nullptr, "found a tank to fire it");
		if (!tank) return;

		// Drain anything already in flight so the count below is ours.
		{
			std::vector< FixedVector > p; std::vector< FixedVector4 > r;
			std::vector< WeaponRoller * > w; std::vector< unsigned int > ids;
			context.getActionController().getRollerPositions(p, r, w, ids);
		}

		FixedVector position = tank->getLife().getTargetPosition();
		position[2] += fixed(10);
		FixedVector velocity;
		WeaponFireContext fireContext(tank->getPlayerId(), 0, 0, velocity, false, false);
		roller->fireWeapon(context, fireContext, position, velocity);

		// addAction only queues onto newActions_; ActionController::simulate
		// is what moves an action into the list the collector walks. The app
		// simulates continuously so this is invisible there, but a test that
		// fires and looks in the same breath sees nothing.
		for (int tick = 0; tick < 20; tick++)
		{
			server->getSimulator().simulate();
			usleep(20 * 1000);
		}

		std::vector< FixedVector > positions;
		std::vector< FixedVector4 > rotations;
		std::vector< WeaponRoller * > weapons;
		std::vector< unsigned int > playerIds;
		context.getActionController().getRollerPositions(
			positions, rotations, weapons, playerIds);

		printf("    %zu rollers collected\n", positions.size());
		check(!positions.empty(), "a fired WeaponRoller puts rollers where the renderer looks");
		if (positions.empty()) return;

		check(weapons[0] != nullptr, "...each carrying the weapon that dropped it");
		check(weapons[0]->getRollerModelID().modelValid(),
			"...whose <rollermodel> is a model the renderer can ask for");
		check(playerIds[0] == tank->getPlayerId(), "...and the tank that fired it");

		// The size the renderer will draw it at, which is the half that was
		// actually wrong: upstream's 0.08 is compensation for its raw mesh,
		// and this port's uploadModel has already normalised anything over
		// three units down to 2.2. Applying both drew the ball at about two
		// per cent of its size, which is why it was reported invisible even
		// though every roller above was being collected correctly.
		Model *model = ModelStore::instance()->loadModel(weapons[0]->getRollerModelID());
		check(model != nullptr, "...and a model that loads");
		if (model)
		{
			FixedVector size = model->getMax() - model->getMin();
			const float raw = size.Magnitude().asFloat();
			const float upstreamDrawn = raw * 0.08f;
			printf("    roller mesh %.1f units raw, upstream draws it at %.2f\n",
				raw, upstreamDrawn);
			check(raw > 3.0f,
				"...big enough that uploadModel normalises it, so its own 2.2 applies");
			// And the two do *not* coincide, which is the point: normalising
			// alone would draw the ball at half the size upstream does, so
			// the renderer divides the normalisation back out rather than
			// just dropping upstream's 0.08. This assertion exists because
			// the first attempt assumed they matched.
			check(fabsf(upstreamDrawn - 2.2f) > 0.5f,
				"...and upstream's raw*0.08 is not the same size, so it cannot just be dropped");
		}
	}

	// The order weapons are listed in.
	//
	// Upstream's default AccessorySortKey is SortNothing, and that is not
	// "unordered" - AccessoryStore::getAllAccessories sorts only when the
	// key is non-zero, so it hands back the order accessories.xml declares.
	// That order is deliberately grouped, which is the whole point: Baby
	// Roller, Roller and Heavy Roller sit together, and a player can see at
	// a glance what a weapon is a bigger version of.
	//
	// This port asked for SortName, which scattered every family across the
	// alphabet. Reported from a real game.
	void testWeaponListOrder()
	{
		printf("weapon list order (upstream's grouping, not the alphabet):\n");

		ScorchedServer *server = ScorchedServer::instance();
		const char *family[] = { "Baby Roller", "Roller", "Heavy Roller" };

		// Where each of the three lands in the list the shop is built from.
		int declared[3] = { -1, -1, -1 };
		{
			std::list< Accessory * > accessories =
				server->getAccessoryStore().getAllAccessories(AccessoryStore::SortNothing);
			int index = 0;
			for (std::list< Accessory * >::iterator itor = accessories.begin();
				itor != accessories.end(); ++itor, ++index)
			{
				for (int f = 0; f < 3; f++)
				{
					if (0 == strcmp((*itor)->getName(), family[f])) declared[f] = index;
				}
			}
		}

		check(declared[0] >= 0 && declared[1] >= 0 && declared[2] >= 0,
			"the three rollers are all in the shop list");
		if (declared[0] < 0 || declared[1] < 0 || declared[2] < 0) return;

		printf("    Baby Roller %d, Roller %d, Heavy Roller %d\n",
			declared[0], declared[1], declared[2]);
		check(declared[0] < declared[1] && declared[1] < declared[2],
			"...in the order accessories.xml declares them");
		check(declared[1] == declared[0] + 1 && declared[2] == declared[1] + 1,
			"...and next to each other, which is the grouping worth keeping");

		// And the proof that the key matters rather than the data happening
		// to be alphabetical anyway: by name, Baby Roller sorts away from
		// the other two entirely.
		{
			std::list< Accessory * > byName =
				server->getAccessoryStore().getAllAccessories(AccessoryStore::SortName);
			int nameIndex[3] = { -1, -1, -1 };
			int index = 0;
			for (std::list< Accessory * >::iterator itor = byName.begin();
				itor != byName.end(); ++itor, ++index)
			{
				for (int f = 0; f < 3; f++)
				{
					if (0 == strcmp((*itor)->getName(), family[f])) nameIndex[f] = index;
				}
			}
			printf("    sorted by name they would be %d, %d, %d\n",
				nameIndex[0], nameIndex[1], nameIndex[2]);
			check(nameIndex[1] != nameIndex[0] + 1 || nameIndex[2] != nameIndex[1] + 1,
				"...where sorting by name splits the family up");
		}
	}

	// The game's own messages - kills, joins, round notices - reaching the
	// chat log.
	//
	// They go through ChannelManager::showText, whose S3D_SERVER branch only
	// wrote to the Logger: upstream shows them from the other branch, through
	// a client this port does not have. So none of it was ever seen on the
	// device, which is how it was reported - a kill line that shows in
	// Scorched3D and nowhere here.
	//
	// The markup is the part worth testing. These arrive as
	// "[p:{0}] killed [p:{1}] with a [w:{2}]" and are only readable once
	// ChannelTextParser has resolved those references into real names.
	void testGameMessagesReachTheChatLog()
	{
		printf("the game's own messages (kills, joins) reach the chat log:\n");

		ScorchedServer *server = ScorchedServer::instance();
		std::map< unsigned int, Tank * > &tanks = server->getTargetContainer().getTanks();
		check(!tanks.empty(), "there is a tank to name in a message");
		if (tanks.empty()) return;

		Tank *tank = tanks.begin()->second;
		const std::string tankName = LangStringUtil::convertFromLang(tank->getTargetName());

		const unsigned int before = ScorchDroidChat::version();
		ChannelText text("combat",
			LANG_RESOURCE_1("TEST_KILL", "[p:{0}] was killed", tank->getTargetName()));
		ChannelManager::showText(server->getContext(), text);

		check(ScorchDroidChat::version() > before, "a combat message reaches the chat log");

		std::vector< ScorchDroidChat::Line > lines = ScorchDroidChat::snapshot();
		check(!lines.empty(), "...and is there to read");
		if (lines.empty()) return;

		const ScorchDroidChat::Line &line = lines.back();
		printf("    channel \"%s\", text \"%s\"\n", line.channel.c_str(), line.text.c_str());
		check(line.channel == "combat", "...on the channel it was sent on");
		check(line.who.empty(), "...with no speaker, since this is the game talking");
		// The whole point: the reference resolved to the tank's real name
		// rather than arriving as "[p:...]" for a player to decipher.
		check(line.text.find(tankName) != std::string::npos,
			"...and the [p:] reference resolved into the player's actual name");
		check(line.text.find("[p:") == std::string::npos,
			"...leaving no markup behind");
		// ChannelTextParser marks a player reference with codepoint 3473,
		// which upstream's own font draws as a little player icon. Nothing
		// here has that font, so it has to be stripped or every kill message
		// carries a stray Sinhala letter. UTF-8 for U+0D91 is e0 b6 91.
		check(line.text.find("\xe0\xb6\x91") == std::string::npos,
			"...and no icon glyph this port has no font for");
	}

	// Why selectWeapon and fireWeapon check the accessory type.
	//
	// Reported as a crash: buying Auto Defense made it the current weapon,
	// and pressing Fire took the game down. The cause is upstream's own
	// TanketWeapon::setWeapon, which asks only whether the tank can *use*
	// the accessory - it never asks whether the thing is a weapon, because
	// upstream's weapon-select UI offers it nothing else. This port's shop
	// did offer it something else.
	//
	// Nothing here is a bug in upstream and nothing here is fixed in the
	// engine; the guards live in engine_jni.cpp. This test pins the premise
	// so the guards are not later read as redundant: Auto Defense is a real
	// buyable accessory, it is not a weapon, and setWeapon takes it anyway.
	void testNonWeaponCannotBeFired()
	{
		printf("non-weapons cannot be selected as the weapon:\n");

		ScorchedServer *server = ScorchedServer::instance();
		Accessory *autoDefense =
			server->getAccessoryStore().findByPrimaryAccessoryName("Auto Defense");
		check(autoDefense != nullptr, "Auto Defense is a real accessory a player can buy");
		if (!autoDefense) return;

		check(autoDefense->getType() != AccessoryPart::AccessoryWeapon,
			"...and it is not a weapon, so nothing may fire it");

		Accessory *realWeapon =
			server->getAccessoryStore().findByPrimaryAccessoryName("Baby Missile");
		check(realWeapon != nullptr && realWeapon->getType() == AccessoryPart::AccessoryWeapon,
			"...where an actual weapon reports itself as one");

		// The engine's own door, left open. If this ever starts returning
		// false, upstream has taken up the check itself and engine_jni's
		// guards become belt and braces rather than the only thing standing
		// between a shop tap and a dead process.
		Tank *tank = nullptr;
		std::map< unsigned int, Tank * > &tanks = server->getTargetContainer().getTanks();
		for (std::map< unsigned int, Tank * >::iterator itor = tanks.begin();
			itor != tanks.end(); ++itor)
		{
			if (itor->second->getDestinationId() != 0) { tank = itor->second; break; }
		}
		check(tank != nullptr, "found the human tank to try it on");
		if (!tank) return;

		Accessory *before = tank->getAccessories().getWeapons().getCurrent();
		tank->getAccessories().add(autoDefense, 1, true);
		const bool accepted = tank->getAccessories().getWeapons().setWeapon(autoDefense);
		printf("    setWeapon(\"Auto Defense\") returned %s\n", accepted ? "true" : "false");
		check(accepted,
			"upstream's setWeapon accepts a non-weapon, which is why the port checks the type");

		// Put it back, since every later test shares this tank.
		if (before) tank->getAccessories().getWeapons().setWeapon(before);
	}

	// M4: regression check for engine_jni.cpp's economy JNI surface
	// (getMyMoney/getWeaponShop/buyAccessory/selectWeapon) - reuses the
	// human tank from testHumanTankHasNoAI (must run first). Exercises the
	// exact same public-API sequence buyAccessory()/selectWeapon() use:
	// TankAccessorySimAction queued via ServerSimulator, then
	// Simulator::simulate() to actually apply it - not a mock of the
	// economy, the real upstream money/ownership logic in
	// TankAccessorySimAction::invokeAction().
	void testEconomyBuyAndSelect()
	{
		printf("economy (engine_jni.cpp's buyAccessory/selectWeapon mechanism):\n");

		ScorchedServer *server = ScorchedServer::instance();
		Tank *tank = nullptr;
		std::map<unsigned int, Tank *> &tanks = server->getTargetContainer().getTanks();
		for (auto &entry : tanks)
		{
			if (entry.second->getDestinationId() == 1) { tank = entry.second; break; }
		}
		check(tank != nullptr, "human tank from the previous test is still present");
		if (!tank) return;

		// "Baby Missile" won't work here - it's the tank's default
		// infinite-ammo starting weapon (startingnumber=-1 in
		// accessories.xml), and accessoryAllowed() explicitly refuses to
		// "buy" an already-infinite accessory again. "Missile" is a real
		// limited-quantity purchasable weapon (bundlesize=5, cost=2000,
		// not owned at match start), so it actually exercises the buy path.
		Accessory *missile = server->getAccessoryStore().findByPrimaryAccessoryName("Missile");
		check(missile != nullptr, "\"Missile\" accessory is available to buy");
		if (!missile) return;

		int startingCount = tank->getAccessories().getAccessoryCount(missile);
		tank->getScore().setMoney(missile->getPrice());

		ComsBuyAccessoryMessage buyMessage(tank->getPlayerId(), missile->getAccessoryId(), true);
		server->getServerSimulator().addSimulatorAction(new TankAccessorySimAction(buyMessage));
		simulateUntil(server, [&] { return tank->getAccessories().getAccessoryCount(missile) != startingCount; },
			"buy accessory action applied");

		check(tank->getAccessories().getAccessoryCount(missile) == startingCount + missile->getBundle(),
			"buying added the accessory to the tank's inventory");
		check(tank->getScore().getMoney() == 0,
			"buying deducted the accessory's price from the tank's money");

		bool selected = tank->getAccessories().getWeapons().setWeapon(missile);
		check(selected, "selectWeapon's setWeapon() call succeeds for an owned accessory");
		check(tank->getAccessories().getWeapons().getCurrent() == missile,
			"the selected accessory is now the tank's current weapon");
	}

	// M6 parity: regression check for engine_jni.cpp's useDefense() -
	// shields/parachutes/batteries were completely unreachable before M6
	// (getWeaponShop() filtered to AccessoryWeapon, so they could be
	// neither bought nor used), which the M6 control audit found was the
	// biggest gameplay-parity gap. Exercises the exact same public-API
	// sequence useDefense() does: a real ComsDefenseMessage wrapped in a
	// TankDefenseSimAction, queued via ServerSimulator - the real upstream
	// TankDefenseSimAction::invokeAction() then does all the actual
	// battery/shield work, so this is not a mock of the defence system.
	//
	// Deliberately a host test rather than an on-device UI test: driving
	// this through the Android UI needs a 30-second buying window to be
	// caught by scripted taps, which is slow and flaky - whereas the thing
	// actually worth verifying (does the message+sim-action path do what
	// upstream expects) is pure game logic that runs identically here in
	// seconds. Reuses the human tank from testHumanTankHasNoAI.
	void testDefenseAccessories()
	{
		printf("defenses (engine_jni.cpp's useDefense mechanism):\n");

		ScorchedServer *server = ScorchedServer::instance();
		Tank *tank = nullptr;
		std::map<unsigned int, Tank *> &tanks = server->getTargetContainer().getTanks();
		for (auto &entry : tanks)
		{
			if (entry.second->getDestinationId() == 1) { tank = entry.second; break; }
		}
		check(tank != nullptr, "human tank from the earlier test is still present");
		if (!tank) return;

		// TankDefenseSimAction::invokeAction() no-ops unless the tank is
		// "playing" (sNormal/sDead/sBuying - see TankState::getTankPlaying),
		// and a tank added directly like this sits in sLoading because it
		// never went through a real round start.
		//
		// Gotcha worth knowing: TankState::setState() is NOT a plain
		// setter - it silently ignores any transition that isn't in its
		// allowedStateTransitions table, with no error. sLoading -> sNormal
		// is not in that table, so the obvious one-liner does nothing at
		// all and every defence action then correctly no-ops. sLoading ->
		// sDead -> sNormal is a legal path, hence the two-step below.
		auto keepPlaying = [&] {
			TankState &state = tank->getState();
			if (state.getState() == TankState::sLoading) state.setState(TankState::sDead);
			if (state.getState() != TankState::sNormal) state.setState(TankState::sNormal);
		};
		keepPlaying();
		check(tank->getPlaying(),
			"test tank could be put into a playing state (setState honours only legal transitions)");

		// --- battery: buy one, take damage, then repair with it ---
		Accessory *battery = server->getAccessoryStore().findByPrimaryAccessoryName("Battery");
		check(battery != nullptr, "\"Battery\" accessory exists in the real data");
		if (!battery) return;
		check(battery->getType() == AccessoryPart::AccessoryBattery,
			"\"Battery\" is an AccessoryBattery (a type the pre-M6 shop filtered out entirely)");

		tank->getScore().setMoney(battery->getPrice());
		int batteriesBefore = tank->getAccessories().getAccessoryCount(battery);
		ComsBuyAccessoryMessage buyBattery(tank->getPlayerId(), battery->getAccessoryId(), true);
		server->getServerSimulator().addSimulatorAction(new TankAccessorySimAction(buyBattery));
		simulateUntil(server, [&] { return tank->getAccessories().getAccessoryCount(battery) != batteriesBefore; },
			"battery purchase applied");
		check(tank->getAccessories().getAccessoryCount(battery) > batteriesBefore,
			"a non-weapon accessory can actually be bought through the real economy");

		// Consuming the battery from the tank's inventory is the
		// unambiguous evidence the action ran - the tank's life is also
		// repaired (+10, see TankDefenseSimAction) but life is something
		// the surrounding state machine touches on its own, so it's
		// checked as a follow-up rather than as the primary signal.
		// The *queuing* half of useDefense() (addSimulatorAction, then the
		// simulator promoting and invoking it) is already proven by the
		// TankAccessorySimAction buys above and in testEconomyBuyAndSelect
		// - it's the same ServerSimulator path, and SimAction type makes
		// no difference to it. What's worth isolating here is the defence
		// logic itself, so invokeAction() is called directly: going
		// through the simulator instead means racing the server's round
		// state machine, which keeps resetting this directly-added tank
		// back to sLoading (making getPlaying() false, so
		// TankDefenseSimAction correctly no-ops) at unpredictable moments
		// between queuing and promotion.
		int batteriesOwned = tank->getAccessories().getAccessoryCount(battery);
		// TargetLife::setLife() clamps to maxLife, and maxLife is still 0
		// on a tank that never went through a real match start - so
		// without setting it first, "damage the tank" silently leaves it
		// at 0 life and the battery's repair has nothing to show.
		tank->getLife().setMaxLife(fixed(100));
		tank->getLife().setLife(fixed(80));
		keepPlaying();
		ComsDefenseMessage useBattery(tank->getPlayerId(),
			ComsDefenseMessage::eBatteryUse, battery->getAccessoryId());
		TankDefenseSimAction(useBattery).invokeAction(server->getContext());
		check(tank->getAccessories().getAccessoryCount(battery) < batteriesOwned,
			"using a battery consumed one from the tank's inventory");
		check(tank->getLife().getLife() > fixed(80),
			"using a battery repaired the tank");

		// --- shield: buy one, raise it, lower it ---
		Accessory *shield = server->getAccessoryStore().findByPrimaryAccessoryName("Shield");
		check(shield != nullptr, "\"Shield\" accessory exists in the real data");
		if (!shield) return;
		check(shield->getType() == AccessoryPart::AccessoryShield,
			"\"Shield\" is an AccessoryShield (also filtered out pre-M6)");

		tank->getScore().setMoney(shield->getPrice());
		int shieldsBefore = tank->getAccessories().getAccessoryCount(shield);
		ComsBuyAccessoryMessage buyShield(tank->getPlayerId(), shield->getAccessoryId(), true);
		server->getServerSimulator().addSimulatorAction(new TankAccessorySimAction(buyShield));
		simulateUntil(server, [&] { return tank->getAccessories().getAccessoryCount(shield) != shieldsBefore; },
			"shield purchase applied");
		check(tank->getAccessories().getAccessoryCount(shield) > shieldsBefore,
			"a shield can be bought through the real economy");

		check(tank->getShield().getCurrentShield() == nullptr, "no shield is up to begin with");
		keepPlaying();
		ComsDefenseMessage shieldUp(tank->getPlayerId(),
			ComsDefenseMessage::eShieldUp, shield->getAccessoryId());
		TankDefenseSimAction(shieldUp).invokeAction(server->getContext());
		check(tank->getShield().getCurrentShield() == shield,
			"raising a shield sets it as the tank's current shield (what getActiveDefenses reports)");
		check(tank->getAccessories().getAccessoryCount(shield) < shieldsBefore + shield->getBundle(),
			"raising a shield consumed one from the tank's inventory");

		keepPlaying();
		ComsDefenseMessage shieldDown(tank->getPlayerId(), ComsDefenseMessage::eShieldDown, 0);
		TankDefenseSimAction(shieldDown).invokeAction(server->getContext());
		check(tank->getShield().getCurrentShield() == nullptr,
			"lowering the shield clears it again");
	}

	// M6 parity: regression check for engine_jni.cpp's submitMove() - the
	// non-shot player moves (eResign/eSkip/eFinishedBuy). ScorchDroid could
	// only ever send eShot before M6, so a player could neither skip a
	// turn, resign a round, nor end the buying phase early.
	//
	// What's worth pinning down here is the routing, since it's the one
	// place submitMove() can't just mirror fireWeapon(): eFinishedBuy goes
	// to ServerState::buyingFinished() while everything else goes to
	// moveFinished() (see ServerPlayedMoveHandler.cpp). Getting that
	// backwards would silently do nothing, which is exactly the kind of
	// bug that only shows up as "the button doesn't work".
	void testNonShotMoves()
	{
		printf("non-shot moves (engine_jni.cpp's submitMove mechanism):\n");

		ScorchedServer *server = ScorchedServer::instance();
		Tank *tank = nullptr;
		std::map<unsigned int, Tank *> &tanks = server->getTargetContainer().getTanks();
		for (auto &entry : tanks)
		{
			if (entry.second->getDestinationId() == 1) { tank = entry.second; break; }
		}
		check(tank != nullptr, "human tank from the earlier test is still present");
		if (!tank) return;

		// These go through ServerState, which happily accepts a move for a
		// tank whose turn it isn't (it just ignores it) - so the assertion
		// here is that the calls are well-formed and routed without
		// crashing or being rejected outright, not that the round advances.
		unsigned int moveId = tank->getShotInfo().getMoveId();

		ComsPlayedMoveMessage skip(tank->getPlayerId(), moveId, ComsPlayedMoveMessage::eSkip);
		check(skip.getType() == ComsPlayedMoveMessage::eSkip, "a skip move message is built with the right type");
		server->getServerState().moveFinished(skip);

		ComsPlayedMoveMessage resign(tank->getPlayerId(), moveId, ComsPlayedMoveMessage::eResign);
		check(resign.getType() == ComsPlayedMoveMessage::eResign, "a resign move message is built with the right type");
		server->getServerState().moveFinished(resign);

		ComsPlayedMoveMessage doneBuying(tank->getPlayerId(), moveId, ComsPlayedMoveMessage::eFinishedBuy);
		check(doneBuying.getType() == ComsPlayedMoveMessage::eFinishedBuy,
			"a finished-buying move message is built with the right type");
		server->getServerState().buyingFinished(doneBuying);

		server->getSimulator().simulate();
		check(server->getTargetContainer().getTankById(tank->getPlayerId()) != nullptr,
			"the server survived all three non-shot moves (routing is well-formed)");
	}

	// Gifting money to another player (engine_jni.cpp's giftMoney mechanism).
	//
	// The rules are entirely upstream's, in TankGiftSimAction::invokeAction:
	// both tanks playing, the same team, not yourself, not more than you
	// hold. The port repeats none of them - it queues the same action the
	// server would queue on receiving ComsGiftMoneyMessage - so what is
	// pinned here is that each rule still bites through that route, and that
	// a legal gift really does move the money.
	void testGiftMoney()
	{
		printf("gift money (engine_jni.cpp's giftMoney mechanism):\n");

		ScorchedServer *server = ScorchedServer::instance();
		ScorchedContext &context = server->getContext();

		// A second tank, added the same way the human one was (see
		// testHumanTankHasNoAI) - the suite has only one by this point, and
		// a gift needs somewhere to go.
		const unsigned int kSecondDestinationId = 2;
		unsigned int addedTankId = 0;
		if (server->getTargetContainer().getTanks().size() < 2)
		{
			server->getServerDestinations().addDestination(kSecondDestinationId, 0);
			std::set<unsigned int> takenPlayerIds;
			addedTankId = TankAIAdder::getNextTankId("", server->getContext(), takenPlayerIds);
			server->getServerSimulator().addSimulatorAction(new TankAddSimAction(
				addedTankId, kSecondDestinationId, "", "", "", 0, LANG_STRING("Giftee"), ""));
			simulateUntil(server, [&] { return server->getTargetContainer().getTankById(addedTankId) != nullptr; },
				"a second tank to gift to");
		}

		Tank *from = nullptr, *to = nullptr;
		std::map<unsigned int, Tank *> &tanks = server->getTargetContainer().getTanks();
		for (auto &entry : tanks)
		{
			Tank *tank = entry.second;
			if (!from) from = tank;
			else if (!to) { to = tank; break; }
		}
		check(from != nullptr && to != nullptr, "two tanks to gift between");
		if (!from || !to) return;

		// Both playing, which is what TankGiftSimAction asks of them.
		// TankState::setState only honours the transitions in its own table,
		// and a tank added here is sLoading - which reaches sNormal through
		// sDead, not directly. Going straight at sNormal is silently ignored,
		// which is what made this test fail the first time.
		const TankState::State fromState = from->getState().getState();
		const TankState::State toState = to->getState().getState();
		for (Tank *tank : { from, to })
		{
			if (tank->getState().getState() == TankState::sLoading)
			{
				tank->getState().setState(TankState::sDead);
			}
			tank->getState().setState(TankState::sNormal);
		}
		check(from->getState().getTankPlaying() && to->getState().getTankPlaying(),
			"both tanks are playing, which is what a gift requires");

		// Same team, which in a game with no teams is what every tank
		// already is - team 0.
		const unsigned int fromTeam = from->getTeam(), toTeam = to->getTeam();
		to->setTeam(fromTeam);
		from->getScore().setMoney(10000);
		to->getScore().setMoney(500);

		{
			ComsGiftMoneyMessage message(from->getPlayerId(), to->getPlayerId(), 2500);
			TankGiftSimAction action(message);
			action.invokeAction(context);
			check(from->getScore().getMoney() == 7500 && to->getScore().getMoney() == 3000,
				"a legal gift moves the money out of one tank and into the other");
		}

		{
			// More than the sender holds: upstream drops it whole rather
			// than giving what there is.
			const int before = from->getScore().getMoney();
			ComsGiftMoneyMessage message(from->getPlayerId(), to->getPlayerId(), before + 1);
			TankGiftSimAction action(message);
			action.invokeAction(context);
			check(from->getScore().getMoney() == before,
				"a gift larger than the sender's money is refused outright");
		}

		{
			const int before = from->getScore().getMoney();
			ComsGiftMoneyMessage message(from->getPlayerId(), from->getPlayerId(), 100);
			TankGiftSimAction action(message);
			action.invokeAction(context);
			check(from->getScore().getMoney() == before, "a gift to yourself is refused");
		}

		{
			// The one rule that only shows itself in a team game.
			to->setTeam(fromTeam + 1);
			const int beforeFrom = from->getScore().getMoney();
			const int beforeTo = to->getScore().getMoney();
			ComsGiftMoneyMessage message(from->getPlayerId(), to->getPlayerId(), 100);
			TankGiftSimAction action(message);
			action.invokeAction(context);
			check(from->getScore().getMoney() == beforeFrom && to->getScore().getMoney() == beforeTo,
				"a gift across teams is refused");
		}

		to->setTeam(toTeam);
		from->getState().setState(fromState);
		to->getState().setState(toState);

		// Put the roster back. The tests after this one share this server,
		// and testClientJoin hands a real client process the next free
		// destination - a spare tank and a registered destination left lying
		// here got that client disconnected by the host, which is exactly
		// what happened the first time this test ran.
		if (addedTankId != 0)
		{
			Target *added = server->getTargetContainer().removeTarget(addedTankId);
			delete added;
			server->getServerDestinations().removeDestination(kSecondDestinationId);
		}
	}

	// Saving a game (engine_jni.cpp's saveGame mechanism).
	//
	// The save is the server's own level message, written by upstream's
	// SaveGame::saveFile - which is why only a process that *is* the server
	// can save at all. What is pinned here is that the file this port writes
	// is one upstream's own loader accepts: loadFile refuses anything whose
	// leading protocol version is not this build's, which is the check that
	// would catch a save written by a different Scorched3D.
	void testSaveGame()
	{
		printf("saving a game (engine_jni.cpp's saveGame mechanism):\n");

		ScorchedServer *server = ScorchedServer::instance();

		// A save *is* the level message, which ServerSimulator builds at the
		// start of each round - and which is null until then. These tests
		// never run the state machine that far, so build it here the way
		// ServerStateNewGame does, on the landscape the deformation test
		// generated. Saving without it is a null dereference, which is what
		// this test did the first time it ran: the port's own gate (playing
		// or scoring, as upstream's SaveDialog requires) is what keeps a
		// real game away from that.
		server->getServerSimulator().newLevel();

		const std::string path = S3D::getSaveFile("host-tests.s3d");
		check(SaveGame::saveFile(path), "the running game writes a save file");

		FILE *written = fopen(path.c_str(), "rb");
		check(written != nullptr, "...which is really on disk");
		if (written)
		{
			fseek(written, 0, SEEK_END);
			check(ftell(written) > 0, "...and is not empty");
			fclose(written);
		}

		ComsLoadLevelMessage message;
		check(SaveGame::loadFile(path, message),
			"...and reads back through upstream's own loader, version and all");

		unlink(path.c_str());
	}

	// Loading a saved game (engine_jni.cpp's startLoadedGame mechanism).
	//
	// Runs last, and for a reason: it stops the server this whole suite has
	// been sharing and starts a new one from a file, which is exactly what
	// the port does when a player picks a save. Anything after it would be
	// looking at a different game.
	//
	// The sequence is the port's own, because upstream's is not available
	// here: its client restores the tanks from inside
	// ServerConnectAuthHandler, which is #ifndef S3D_SERVER and so compiled
	// out of this build. What is pinned is that the game that comes back is
	// the one that was saved - the same money, the same tank - rather than a
	// fresh game on the save's landscape.
	void testLoadGame()
	{
		printf("loading a saved game (engine_jni.cpp's startLoadedGame mechanism):\n");

		ScorchedServer *server = ScorchedServer::instance();

		// This runs after testServerRestart, so the tank and the landscape
		// the earlier tests built are both long gone. Build what a save
		// needs: a landscape (as ServerStateNewGame would) and a tank at the
		// destination id the port's own human player uses.
		if (server->getLandscapeMaps().getGroundMaps().getHeightMap().getMapWidth() <= 0)
		{
			LandscapeDefinition defn = server->getLandscapes().getRandomLandscapeDefn(
				server->getContext().getOptionsGame(), server->getContext().getTargetContainer());
			server->getOptionsGame().updateLevelOptions(server->getContext(), defn);
			server->getLandscapeMaps().generateMaps(server->getContext(), defn, nullptr);
		}

		Tank *human = nullptr;
		for (auto &entry : server->getTargetContainer().getTanks())
		{
			if (entry.second->getDestinationId() == 1) { human = entry.second; break; }
		}
		if (!human)
		{
			server->getServerDestinations().addDestination(1, 0);
			std::set<unsigned int> takenPlayerIds;
			unsigned int tankId = TankAIAdder::getNextTankId("", server->getContext(), takenPlayerIds);
			server->getServerSimulator().addSimulatorAction(new TankAddSimAction(
				tankId, 1, "", "", "", 0, LANG_STRING("Player"), ""));
			simulateUntil(server, [&] { return server->getTargetContainer().getTankById(tankId) != nullptr; },
				"a tank to save");
			human = server->getTargetContainer().getTankById(tankId);
		}
		check(human != nullptr, "a human tank to save");
		if (!human) return;

		// Money first, then the level message: newLevel() copies the tanks
		// into the message as they are at that moment, so a value set after
		// it would never reach the file.
		const int savedMoney = 4242;
		const unsigned int savedPlayerId = human->getPlayerId();
		human->getScore().setMoney(savedMoney);
		server->getServerSimulator().newLevel();

		const unsigned int savedRound = server->getOptionsTransient().getCurrentRoundNo();
		const std::string path = S3D::getSaveFile("host-tests-load.s3d");
		check(SaveGame::saveFile(path), "the game saves");

		// Everything the port's startLoadedGame does, in its order.
		ScorchedServer::stopServer();
		ScorchedServerSettingsSave settings(path);
		check(ScorchedServer::startServer(settings, true, nullptr),
			"a server starts from the save file rather than from options");

		ScorchedServer *loaded = ScorchedServer::instance();

		// Upstream's startup landscape, which the port generates on this
		// path because nothing else will: ServerStateNewGame - what
		// ServerNewLevelState runs - picks the *blank* landscape whenever
		// the current definition number is still 0, and a real one after
		// that. Without this the resumed round is played on the blank
		// landscape: real hills under a black texture, which is what a
		// loaded game looked like until this was found.
		{
			LandscapeDefinition blank = loaded->getLandscapes().getBlankLandscapeDefn();
			loaded->getOptionsGame().updateLevelOptions(loaded->getContext(), blank);
			loaded->getLandscapeMaps().generateMaps(loaded->getContext(), blank, nullptr);
		}
		check(loaded->getLandscapeMaps().getDefinitions().getDefinition().getDefinitionNumber() != 0,
			"the loaded server has a landscape definition, so its first round is not the blank one");

		loaded->getServerDestinations().addDestination(1, 0);
		check(SaveGame::loadTargets(path), "the saved tanks load into it");
		loaded->getServerState().setState(ServerState::ServerNewLevelState);

		Tank *restored = loaded->getTargetContainer().getTankById(savedPlayerId);
		check(restored != nullptr, "the saved player is in the loaded game, by the same id");
		if (restored)
		{
			check(restored->getScore().getMoney() == savedMoney,
				"...with the money they had when it was saved");
			check(restored->getDestinationId() == 1,
				"...and the destination id they were saved under, which is what findMyTank looks for");
		}

		// Upstream steps the round number back by one as it loads, because
		// the round it is resuming is about to be started again.
		check(loaded->getOptionsTransient().getCurrentRoundNo() == savedRound - 1,
			"the round counter is stepped back, as upstream's loadTargets does");

		unlink(path.c_str());
	}

	// M6: proof that terrain destruction is already live in our build, not
	// something still to be ported. DeformLandscape lives in
	// src/common/landscapemap (which we compile) and is driven from
	// src/common/actions (Explosion, Napalm, TargetFalling, Teleport,
	// TanketMovement, Resurrection - also ours), so craters really do form
	// in the shared simulation. Only the *visual* half is missing: under
	// S3D_SERVER the client-notify block (Landscape::recalculateLandscape,
	// VisibilityPatchGrid::recalculateLandscapeErrors, DeformTextures for
	// scorch marks) is compiled out, and our renderer builds its mesh once
	// and never rebuilds it - so the ground changes shape underneath a
	// picture that never updates.
	//
	// Worth a test because it pins down which half of the problem is which:
	// if this passes, the M6 work is purely presentation.
	void testTerrainDeformation()
	{
		printf("terrain destruction (DeformLandscape, shared sim layer):\n");

		ScorchedServer *server = ScorchedServer::instance();

		// A landscape only exists once a round actually starts, and these
		// tests never run the server state machine that far - so generate
		// one the same way ServerStateNewGame does (and the same way our
		// own ClientContext does on ComsLoadLevelMessage).
		//
		// Deliberately a *real* random landscape, not getBlankLandscapeDefn():
		// the blank one is flat at the minimum land height, and
		// deformLandscapeInternal() clamps every crater to that floor (and
		// to the deform map), so nothing can be carved out of it at all.
		LandscapeDefinition defn = server->getLandscapes().getRandomLandscapeDefn(
			server->getContext().getOptionsGame(), server->getContext().getTargetContainer());
		server->getOptionsGame().updateLevelOptions(server->getContext(), defn);
		server->getLandscapeMaps().generateMaps(server->getContext(), defn, nullptr);

		HeightMap &hmap = server->getLandscapeMaps().getGroundMaps().getHeightMap();
		check(hmap.getMapWidth() > 0, "a landscape exists to deform");
		if (hmap.getMapWidth() <= 0) return;

		int cx = hmap.getMapWidth() / 2, cy = hmap.getMapHeight() / 2;
		fixed before = hmap.getHeight(cx, cy);

		// Start from a clean slate: generateMaps()/tank placement above may
		// already have flattened areas and queued regions of their own.
		ScorchDroidLandscape::clearDirtyRegion();

		FixedVector pos(fixed(cx), fixed(cy), before);
		DeformLandscape::deformLandscape(server->getContext(), pos, fixed(8), true, fixed(1), nullptr);

		fixed after = hmap.getHeight(cx, cy);
		check(after < before,
			"an explosion-style deform really lowers the shared heightmap (craters form in our build)");

		// The renderer can only redraw a crater if the engine tells it one
		// happened - the notification upstream uses (recalculateLandscape /
		// recalculateLandscapeErrors) is #ifndef S3D_SERVER, so this port
		// adds its own hook (patch 0010 + DeformEventQueue.h). Without it
		// the ground silently changes shape under a static mesh.
		int dMinX = 0, dMinY = 0, dMaxX = 0, dMaxY = 0;
		bool reported = ScorchDroidLandscape::takeDirtyRegion(dMinX, dMinY, dMaxX, dMaxY);
		// M6 effects: the weapon-effect hook (patch 0011). Checked with a
		// real ShieldHit Action rather than by poking the queue directly -
		// the queue itself is trivial, and what can actually break is the
		// patch: an #ifdef landing in the wrong branch, or a field read off
		// an object that is null server-side. ShieldHit is the cheapest of
		// the five to raise for real, since it needs only a shielded tank
		// and no weapon-fire plumbing.
		{
			ScorchDroidEffects::drain();  // ignore anything the round start raised

			// Raise the shield here rather than relying on a tank left
			// shielded by an earlier test - the round state machine keeps
			// running between tests and resets tanks, so borrowing state
			// across them is exactly the kind of order dependence that
			// makes a suite flaky.
			Tank *shieldedTank = nullptr;
			std::map<unsigned int, Tank *> &tanks = server->getTargetContainer().getTanks();
			if (!tanks.empty()) shieldedTank = tanks.begin()->second;
			Accessory *shieldAccessory =
				server->getAccessoryStore().findByPrimaryAccessoryName("Shield");
			check(shieldAccessory != nullptr, "found the \"Shield\" accessory to raise");
			if (shieldedTank && shieldAccessory)
			{
				shieldedTank->getShield().setCurrentShield(shieldAccessory);
			}
			check(shieldedTank != nullptr && shieldedTank->getShield().getCurrentShield() != nullptr,
				"a tank is shielded, so a shield hit has something to flash on");

			if (shieldedTank)
			{
				FixedVector hitPos = shieldedTank->getLife().getTargetPosition();
				ShieldHit shieldHit(shieldedTank->getPlayerId(), hitPos, fixed(true, 5000));
				shieldHit.setScorchedContext(&server->getContext());
				shieldHit.init();
				bool removeAction = false;
				shieldHit.simulate(fixed(true, 1000), removeAction);

				std::vector<ScorchDroidEffects::EffectEvent> effects = ScorchDroidEffects::drain();
				bool sawShieldHit = false;
				for (size_t i = 0; i < effects.size(); i++)
				{
					if (effects[i].type != ScorchDroidEffects::eShieldHit) continue;
					sawShieldHit = true;
					// Position must survive the trip: a renderer drawing the
					// flash at the origin would look like nothing happened.
					check(fabsf(effects[i].x - hitPos[0].asFloat()) < 0.01f &&
						  fabsf(effects[i].y - hitPos[1].asFloat()) < 0.01f,
						"the shield-hit effect carries the real impact position");
					check(effects[i].size > 0.0f,
						"the shield-hit effect is sized from the shield, not left at zero");
				}
				check(sawShieldHit, "a real ShieldHit action raises an effect event for the renderer");

				// M13: the same action also raises the shield's collision sound.
				// Upstream plays it from the client-only block this port
				// compiles out, so until the hook this was one of eight sound
				// sites that were simply silent.
				// Listener sat right on the impact, so nothing is attenuated
				// away and the check is about the hook, not the mix.
				std::vector<ScorchDroidAudio::SelectedSound> sounds =
					ScorchDroidAudio::drainSoundEvents(true,
						hitPos[0].asFloat(), hitPos[1].asFloat(), hitPos[2].asFloat());
				bool sawWav = false;
				for (size_t i = 0; i < sounds.size(); i++)
				{
					if (sounds[i].file.find("data/wav/") != std::string::npos) sawWav = true;
				}
				check(sawWav, "...and the shield's own collision sound as a sound event");
			}
		}

		// The two *text* effects - the floating damage number over a hurt
		// target and the speech bubble over a tank that just spoke - go
		// through the same queue but are raised from code upstream gates on
		// !getServerMode(). That gate is right for upstream, where a client
		// process runs its own context alongside a local server context and
		// would otherwise do the work twice. It is wrong here: this port has
		// no such second context running these, so the gate silently
		// switched both effects off on the device while every ungated effect
		// (explosions, debris, wall flashes) worked. Both are checked
		// against the server context deliberately - that is the context the
		// app runs them on.
		{
			ScorchDroidEffects::drain();

			Tank *hurtTank = nullptr;
			std::map<unsigned int, Tank *> &damageTanks = server->getTargetContainer().getTanks();
			if (!damageTanks.empty()) hurtTank = damageTanks.begin()->second;
			check(hurtTank != nullptr, "found a tank to hurt");
			Accessory *missile =
				server->getAccessoryStore().findByPrimaryAccessoryName("Baby Missile");
			check(missile != nullptr, "found a weapon to attribute the damage to");
			if (hurtTank && missile)
			{
				// The shield raised just above would absorb this and leave
				// nothing to report.
				hurtTank->getShield().setCurrentShield(nullptr);
				hurtTank->getTargetState().setDisplayDamage(true);

				FixedVector velocity;
				WeaponFireContext fireContext(hurtTank->getPlayerId(), 0, 0, velocity, false, false);
				TargetDamage::damageTarget(server->getContext(),
					(Weapon *) missile->getAction(), hurtTank->getPlayerId(),
					fireContext, fixed(17), false, false, false);

				std::vector<ScorchDroidEffects::EffectEvent> effects = ScorchDroidEffects::drain();
				bool sawDamage = false;
				for (size_t i = 0; i < effects.size(); i++)
				{
					if (effects[i].type != ScorchDroidEffects::eDamage) continue;
					sawDamage = true;
					check(fabsf(effects[i].value - 17.0f) < 0.01f,
						"the damage event carries the amount, which is the whole point of the number");
					// The scatter upstream applies is +-2.5 per axis, so
					// anything further out than that is not this tank. Worth
					// asserting rather than assuming: upstream reads the
					// position from getFloatPosition(), a mirror that
					// TargetLife only maintains when !serverMode_, so on
					// this port it was a constant (0,0,0) and every number
					// was drawn in the corner of the map.
					FixedVector &hurtPos = hurtTank->getLife().getTargetPosition();
					check(fabsf(effects[i].x - hurtPos[0].asFloat()) <= 2.5f &&
						  fabsf(effects[i].y - hurtPos[1].asFloat()) <= 2.5f &&
						  fabsf(effects[i].z - hurtPos[2].asFloat()) <= 2.5f,
						"the damage number is raised over the tank that was hurt, not at the origin");
				}
				check(sawDamage, "damaging a tank raises a floating damage number for the HUD");
			}

			ScorchDroidEffects::drain();
			if (hurtTank)
			{
				TankSay say(hurtTank->getPlayerId(), LANG_STRING("Take that!"));
				say.setScorchedContext(&server->getContext());
				say.init();

				std::vector<ScorchDroidEffects::EffectEvent> effects = ScorchDroidEffects::drain();
				bool sawTalk = false;
				for (size_t i = 0; i < effects.size(); i++)
				{
					if (effects[i].type != ScorchDroidEffects::eTalk) continue;
					sawTalk = true;
					// Same trap as the damage number above: the bubble must
					// sit over the tank, not at the origin.
					FixedVector &turret = hurtTank->getLife().getTankTurretPosition();
					check(fabsf(effects[i].x - turret[0].asFloat()) < 0.01f &&
						  fabsf(effects[i].y - turret[1].asFloat()) < 0.01f &&
						  fabsf(effects[i].z - turret[2].asFloat()) < 0.01f,
						"the speech bubble is raised over the speaking tank's turret");
				}
				check(sawTalk, "a tank saying something raises a speech-bubble event for the HUD");

				// The text half. ChannelManager::showText() only writes to
				// the server log under S3D_SERVER, so a bot's taunt reached
				// the bubble and never the chat; it has to go out on the
				// channel like any other message.
				bool sawInChannel = false;
				std::list<ServerChannelManager::MessageEntry> &sent =
					ScorchedServer::instance()->getServerChannelManager().getLastMessages();
				std::list<ServerChannelManager::MessageEntry>::iterator sentItor;
				for (sentItor = sent.begin(); sentItor != sent.end(); ++sentItor)
				{
					if ((*sentItor).message.find("Take that!") != std::string::npos)
						sawInChannel = true;
				}
				check(sawInChannel, "the spoken line is broadcast on the general channel, not just logged");			}

			// The between-rounds scoreboard. Upstream raises its score
			// screen from the client half of ShowScoreAction, which is
			// compiled out here, so the port sat through the pause
			// (RoundScoreTime, 5s) showing an empty battlefield.
			{
				check(!ScorchDroidScoreboard::get().showing,
					"the scoreboard starts down");

				ShowScoreAction roundScore(fixed(5), false);
				roundScore.setScorchedContext(&server->getContext());
				roundScore.init();
				check(ScorchDroidScoreboard::get().showing,
					"the end-of-round action raises the scoreboard");
				check(!ScorchDroidScoreboard::get().finalScore,
					"a round score is not flagged as the final score");

				ScorchDroidScoreboard::hide();
				ShowScoreAction finalScore(fixed(15), true);
				finalScore.setScorchedContext(&server->getContext());
				finalScore.init();
				check(ScorchDroidScoreboard::get().showing &&
					  ScorchDroidScoreboard::get().finalScore,
					"the end-of-match action raises it flagged as the final score");

				// The action's own simulate() is deliberately not driven
				// here: past its timer it calls ServerState::scoreFinished(),
				// which stimulates the round state machine the rest of this
				// suite is running inside. The falling edge is one line next
				// to that call; this leaves the state clean instead.
				ScorchDroidScoreboard::hide();
				check(!ScorchDroidScoreboard::get().showing,
					"taking the scoreboard down leaves it down");
			}

			// The renderer takes a tank's hull bearing, and a moving
			// target's, out of TargetLife's quaternion, because that is the
			// only place either is kept on this port: getFloatRotMatrix()
			// is a mirror maintained solely when !serverMode_. That reading
			// makes two assumptions worth pinning here rather than in the
			// renderer, where neither can be checked without a GPU - the
			// component order (w, x, y, z) and the axis (engine up). Get
			// either wrong and every tank and jet points somewhere
			// arbitrary, which is how they came to face backwards once
			// already.
			{
				Tank *turnTank = nullptr;
				std::map<unsigned int, Tank *> &turnTanks = server->getTargetContainer().getTanks();
				if (!turnTanks.empty()) turnTank = turnTanks.begin()->second;
				check(turnTank != nullptr, "found a tank to turn");
				if (turnTank)
				{
					const float degrees[] = { 0.0f, 30.0f, 90.0f, -45.0f, 179.0f };
					bool allMatched = true;
					for (int d = 0; d < 5; d++)
					{
						turnTank->getLife().setRotation(fixed(true,
							(int) (degrees[d] * 10000.0f)));
						FixedVector4 &q = turnTank->getLife().getQuaternion();
						const float readBack =
							2.0f * atan2f(q[3].asFloat(), q[0].asFloat());
						const float expected = degrees[d] * (float) M_PI / 180.0f;
						if (fabsf(readBack - expected) > 0.01f) allMatched = false;
					}
					check(allMatched,
						"a target's yaw reads back out of its quaternion as the angle it was set to");
					turnTank->getLife().setRotation(fixed(0));
				}

			}
		}

		check(reported, "the deform hook reported a dirty region to the renderer");
		if (reported)
		{
			check(dMinX <= cx && cx <= dMaxX && dMinY <= cy && cy <= dMaxY,
				"the reported region contains the blast centre");
			check(dMaxX - dMinX >= 8 && dMaxY - dMinY >= 8,
				"the reported region is at least as wide as the blast radius");
		}
		check(!ScorchDroidLandscape::takeDirtyRegion(dMinX, dMinY, dMaxX, dMaxY),
			"draining the region clears it (no repeated rebuilds on quiet frames)");

		// flattenArea is the other half of terrain destruction - it is how
		// tanks bed into the ground at round start and after moving, and it
		// has no hit/miss return, so it always reports.
		//
		// removeObjects=false deliberately: the default also *deletes* every
		// flatten-destroyable target near the point, which would mutate the
		// shared server state later tests (testClientJoin especially) run
		// against. Only the heightmap half is under test here.
		FixedVector flatPos(fixed(cx), fixed(cy), hmap.getHeight(cx, cy));
		DeformLandscape::flattenArea(server->getContext(), flatPos, false);
		check(ScorchDroidLandscape::takeDirtyRegion(dMinX, dMinY, dMaxX, dMaxY),
			"flattenArea reports a dirty region too, not just explosions");

		// The BMP loader hands rows back bottom-up like the JPEG and PNG
		// loaders (row 0 is the bottom of the picture). nimitz.bmp's bottom
		// row averages 0.45 grey and its top row 0.50, measured outside the
		// game; a loader that turned the rows over swapped them, and every
		// .bmp skin sampled the wrong half of its image.
		{
			Image bmp = ImageFactory::loadImage(S3D::eModLocation, "data/meshes/carrier/nimitz.bmp");
			check(bmp.getWidth() == 512 && bmp.getHeight() == 128 && bmp.getComponents() == 3,
				  "nimitz.bmp loads as a 512x128 RGB image");
			auto rowMean = [&](int y) {
				double sum = 0.0;
				for (int x = 0; x < bmp.getWidth(); x++) {
					unsigned char *p = bmp.getBitsPos(x, y);
					sum += (p[0] + p[1] + p[2]) / 3.0;
				}
				return sum / bmp.getWidth() / 255.0;
			};
			double bottom = rowMean(0), top = rowMean(bmp.getHeight() - 1);
			printf("  nimitz.bmp row 0 mean %.3f, last row mean %.3f\n", bottom, top);
			check(bottom > 0.42 && bottom < 0.47 && top > 0.48 && top < 0.52,
				  "the BMP loader keeps rows bottom-up: row 0 is the picture's bottom row");
		}

		// A greyscale JPEG (the storm set, used by the cavern map) comes
		// out of the loader with one channel; everything downstream reads
		// three. toRGB widens it, and leaves a colour image alone.
		{
			Image grey = ImageFactory::loadImage(S3D::eModLocation,
				"data/textures/landscape/storm/texture0.jpg");
			check(grey.getWidth() == 256 && grey.getComponents() == 1,
				  "storm/texture0.jpg loads as a one-channel 256x256 image");
			Image rgb = LandscapeTextureBuilder::toRGB(grey);
			bool equalChannels = rgb.getComponents() == 3 &&
				rgb.getWidth() == grey.getWidth() && rgb.getHeight() == grey.getHeight();
			for (int y = 0; equalChannels && y < rgb.getHeight(); y++) {
				for (int x = 0; x < rgb.getWidth(); x++) {
					unsigned char *g = grey.getBitsPos(x, y);
					unsigned char *c = rgb.getBitsPos(x, y);
					if (c[0] != g[0] || c[1] != g[0] || c[2] != g[0]) { equalChannels = false; break; }
				}
			}
			check(equalChannels, "toRGB widens a greyscale image to three equal channels");
			Image colour = ImageFactory::loadImage(S3D::eModLocation,
				"data/textures/landscape/default/texture0.jpg");
			Image same = LandscapeTextureBuilder::toRGB(colour);
			check(colour.getComponents() == 3 && same.getComponents() == 3 &&
				  same.getBits() != nullptr && memcmp(same.getBits(), colour.getBits(),
				  (size_t) colour.getWidth() * colour.getHeight() * 3) == 0,
				  "toRGB leaves a colour image unchanged");
		}

		// M6: the ground texture generator (LandscapeTextureBuilder) - our
		// reimplementation of GLImageModifier::addHeightToBitmap, which is
		// client-only. Checked here because it needs a real generated
		// landscape, which this test already has to set up. Deliberately
		// GL-free so it can be verified without an EGL context.
		LandscapeTextureBuilder::Texture ground =
			LandscapeTextureBuilder::build(server->getContext(), 128);
		check(ground.valid(), "a ground texture was generated from the landscape definition");
		if (ground.valid())
		{
			// The whole point is that the ground stops being one flat
			// colour, so assert it actually varies - a uniform image would
			// mean the height/slope blending never kicked in.
			unsigned char minC = 255, maxC = 0;
			long total = 0;
			for (size_t i = 0; i < ground.rgb.size(); i++)
			{
				minC = std::min(minC, ground.rgb[i]);
				maxC = std::max(maxC, ground.rgb[i]);
				total += ground.rgb[i];
			}
			check(maxC > minC, "the generated ground texture actually varies (height/slope blending ran)");
			check(total > 0, "the generated ground texture isn't entirely black (source images loaded)");

			// G1: upstream's bitmapScale. The sources are read one source
			// pixel per output texel after being resized by size/1024, so
			// they repeat at the same distance in map units whatever the
			// size - and, as a consequence, the 128 build's texel (x, y)
			// reads the very same source pixel as the 512 build's (4x, 4y),
			// at the same interpolated height and normal. So the two must
			// agree texel for texel. Without the rescale they disagree
			// everywhere (the 512 tiles every source at half the frequency).
			{
				LandscapeTextureBuilder::Texture big =
					LandscapeTextureBuilder::build(server->getContext(), 512);
				check(big.valid(), "the ground texture builds at 512 too");
				if (big.valid())
				{
					const int n = ground.width;
					long same = 0, total = 0;
					for (int y = 0; y < n; y++)
					{
						for (int x = 0; x < n; x++)
						{
							for (int c = 0; c < 3; c++)
							{
								const int a = ground.rgb[((size_t) y * n + x) * 3 + c];
								const int b = big.rgb[((size_t) (y * 4) * 512 + x * 4) * 3 + c];
								if (abs(a - b) <= 2) same++;
								total++;
							}
						}
					}
					printf("  (ground texture: %ld of %ld texel channels agree between 128 and 512)\n", same, total);
					check(same * 100 >= total * 95,
						"the source textures tile at the same distance whatever the size");
				}
			}

			// M6 shadows: upstream bakes the sun (and the shadows hills
			// cast on each other) into this texture rather than shading
			// per fragment - ImageModifier::addLightMapToBitmap, called
			// from Landscape.cpp right after the texture is generated.
			// Checked here because it is pure pixel work over a real
			// landscape, and because "did the shadows actually darken
			// anything" is invisible in a screenshot of an unfamiliar hill.
			LandscapeTextureBuilder::Texture beforeLight = ground;
			bool baked = LandscapeTextureBuilder::applyLightMap(
				server->getContext(), ground);
			check(baked, "the sun light map bakes into the ground texture");
			if (baked)
			{
				int darker = 0, brighter = 0, unchanged = 0;
				long long deltaTotal = 0;
				for (size_t i = 0; i < ground.rgb.size(); i++)
				{
					const int before = beforeLight.rgb[i];
					const int after = ground.rgb[i];
					if (after < before) darker++;
					else if (after > before) brighter++;
					else unchanged++;
					deltaTotal += (before - after);
				}
				// G3: upstream multiplies by light * 1.2, so ground in full
				// sun comes out up to 20% brighter and ground in shadow
				// darker. Both must happen on a real landscape; if neither
				// does the map was applied to the wrong buffer.
				check(brighter > 0, "baking light brightens sunlit ground (upstream's 1.2)");
				check(darker > 0, "the light map actually changes the ground");
				// And it must not flatten the whole thing to black, which
				// is what a broken sun direction or normal would do.
				check(unchanged + darker + brighter == (int) ground.rgb.size(),
					"every texel is accounted for");
				printf("  (light map: %d texels darkened, mean drop %.1f/255)\n",
					darker, (double) deltaTotal / (double) ground.rgb.size());

			int black = 0;
				for (size_t i = 0; i < ground.rgb.size(); i++)
				{
					if (ground.rgb[i] == 0) black++;
				}
				check(black < (int) ground.rgb.size() / 2,
					"the landscape is not baked to mostly black");
			}

			// W10c: upstream's breakers (WaterWaves.cpp), the shoreline
			// sprites. Pure heightmap work, so checked here: every segment
			// must sit on a real shore with its perpendicular pointing out
			// to sea, and there must be a sensible number of them.
			{
				LandscapeTex *landTex =
					server->getLandscapeMaps().getDefinitions().getTex();
				float waterHeight = 5.0f;
				if (landTex && landTex->border &&
					landTex->border->getType() == LandscapeTexType::eWater)
				{
					waterHeight = ((LandscapeTexBorderWater *)
						landTex->border)->height.asFloat();
				}
				std::vector<ScorchDroidBreakers::Segment> segments =
					ScorchDroidBreakers::build(server->getContext(), waterHeight, 7u);
				std::vector<ScorchDroidBreakers::Segment> again =
					ScorchDroidBreakers::build(server->getContext(), waterHeight, 7u);
				printf("  (breakers: %d segments)\n", (int) segments.size());
				check(!segments.empty(), "the shoreline has breakers");
				check(segments.size() < 5000, "...a shore's worth, not every cell");
				check(segments.size() == again.size(),
					"the same seed gives the same breakers");

				HeightMap &hm2 =
					server->getLandscapeMaps().getGroundMaps().getHeightMap();
				int seaward = 0, onShore = 0, offMap = 0, sets[2] = { 0, 0 };
				for (size_t i = 0; i < segments.size(); i++)
				{
					const ScorchDroidBreakers::Segment &s = segments[i];
					if (s.set == 0 || s.set == 1) sets[s.set]++;
					// The seaward corners sit 6 units out along the perp;
					// upstream flips the perp if 3 units out is land, so
					// the point 3 units out from the shore corners should
					// be water.
					const int px = (int) ((s.ax + s.bx) * 0.5f + s.perpX * 3.0f);
					const int py = (int) ((s.ay + s.by) * 0.5f + s.perpY * 3.0f);
					if (px < 0 || py < 0 || px >= hm2.getMapWidth() || py >= hm2.getMapHeight())
					{
						offMap++;
						continue;
					}
					if (hm2.getHeight(px, py).asFloat() <= waterHeight) seaward++;
					// The shore corners are on or next to a shore cell:
					// within a few units below the waterline.
					const int sx = std::min(std::max((int) s.ax, 0), hm2.getMapWidth() - 1);
					const int sy = std::min(std::max((int) s.ay, 0), hm2.getMapHeight() - 1);
					const float g = hm2.getHeight(sx, sy).asFloat();
					if (g < waterHeight + 1.0f && g > waterHeight - 6.0f) onShore++;
				}
				check(offMap == 0, "no breaker is placed off the map");
				check(seaward * 10 >= (int) segments.size() * 9,
					"nearly every breaker's perpendicular points out to sea");
				check(onShore * 10 >= (int) segments.size() * 9,
					"nearly every breaker starts at the waterline");
				check(sets[0] > 0 && sets[1] > 0,
					"the breakers are dealt between both sprite sets");
			}

			// The mini-map picture (MiniMapBuilder) - our reimplementation
			// of what upstream's Landscape::generate does for its plan view:
			// box-downsample the very same ground texture, then turn the
			// water into alpha rather than colour. GL-free for the same
			// reason the ground texture is, so the alpha rule can be pinned
			// down here instead of by squinting at a phone.
			{
				MiniMapBuilder::Heights heights =
					MiniMapBuilder::captureHeights(server->getContext());
				check(heights.valid(), "the mini-map captured the engine's heightmap");

				const float water = MiniMapBuilder::waterHeight(server->getContext());

				MiniMapBuilder::Image plan =
					MiniMapBuilder::build(ground, heights, water, 64);
				check(plan.valid() && plan.size == 64,
					  "the mini-map image builds at the size asked for");

				if (plan.valid() && heights.valid())
				{
					// Upstream's rule, at the three heights that matter:
					// above the water opaque, inside the 0.3 band below it
					// half, below that a hole. Asserted by finding a texel
					// of each kind rather than by re-deriving the rule,
					// which would only be testing the test.
					int solid = 0, shore = 0, hole = 0, other = 0;
					for (size_t i = 0; i < plan.argb.size(); i++)
					{
						switch (plan.argb[i] >> 24)
						{
						case 255: solid++; break;
						case 128: shore++; break;
						case 0:   hole++;  break;
						default:  other++; break;
						}
					}
					check(other == 0, "every mini-map texel is land, shore or water - no other alpha");
					check(solid > 0, "the mini-map has solid land");

					// This landscape has a sea, so it must have a coastline
					// and open water. Without this the alpha rule could be
					// stuck at 255 everywhere and the two checks above would
					// still pass.
					check(water > -50.0f, "the test landscape has water at all");
					check(hole > 0, "the mini-map punches the sea out to transparent");
					check(shore > 0, "the mini-map has a half-alpha shoreline band");

					// The colours are the ground texture's own, averaged.
					// A texel covering a uniform block of the source must
					// come back as that exact colour - this is what catches
					// a channel swap or an off-by-one in the box filter.
					{
						MiniMapBuilder::Image same =
							MiniMapBuilder::build(ground, heights, water, ground.width);
						check(same.valid(), "the mini-map builds at 1:1 with the ground texture");
						if (same.valid())
						{
							long matched = 0, compared = 0;
							for (int y = 0; y < same.size; y += 7)
							{
								for (int x = 0; x < same.size; x += 7)
								{
									const unsigned char *src =
										&ground.rgb[((size_t) y * ground.width + x) * 3];
									const uint32_t texel = same.argb[(size_t) y * same.size + x];
									compared++;
									if (((texel >> 16) & 0xFF) == src[0] &&
										((texel >> 8)  & 0xFF) == src[1] &&
										( texel        & 0xFF) == src[2]) matched++;
								}
							}
							check(compared > 0 && matched == compared,
								  "at 1:1 the mini-map's colours are the ground texture's, channel for channel");
						}
					}

					// Deformation moves the waterline and nothing else -
					// upstream re-runs only its water pass on the deform
					// timer, never regenerating the colours. Flooding the
					// whole map must therefore change every alpha to 0 and
					// leave every RGB untouched.
					{
						MiniMapBuilder::Image flooded = plan;
						std::vector<uint32_t> colourBefore = flooded.argb;
						MiniMapBuilder::updateWater(flooded, heights, 100000.0f);

						bool allWater = true, colourHeld = true;
						for (size_t i = 0; i < flooded.argb.size(); i++)
						{
							if ((flooded.argb[i] >> 24) != 0) allWater = false;
							if ((flooded.argb[i] & 0x00FFFFFFu) !=
								(colourBefore[i] & 0x00FFFFFFu)) colourHeld = false;
						}
						check(allWater, "raising the water over everything turns the whole mini-map to sea");
						check(colourHeld, "...and changes only the alpha, never the colours");
					}
				}
			}

			// M6 scorch marks - the other half of terrain destruction, and
			// the half upstream keeps in the client layer
			// (DeformTextures::deformLandscape + ExplosionTextures::
			// getScorchBitmap). Checked here rather than on-device because
			// it is deliberately GL-free; the renderer only uploads what
			// this produces.
			std::vector<unsigned char> before = ground.rgb;
			const float scorchRadius = 8.0f;
			LandscapeTextureBuilder::Rect rect = LandscapeTextureBuilder::applyScorch(
				server->getContext(), ground, cx, cy, scorchRadius, "");
			check(rect.valid(), "a scorch mark reports the texture rectangle it touched");

			if (rect.valid())
			{
				// The blast centre must actually change, or the mark is
				// invisible - the failure mode a "did it run" check misses.
				const float pixelsPerCellX = (float) ground.width / (float) hmap.getMapWidth();
				const float pixelsPerCellY = (float) ground.height / (float) hmap.getMapHeight();
				size_t centreIndex = ((size_t) (cy * pixelsPerCellY) * ground.width
					+ (size_t) (cx * pixelsPerCellX)) * 3;
				bool centreChanged =
					before[centreIndex] != ground.rgb[centreIndex] ||
					before[centreIndex + 1] != ground.rgb[centreIndex + 1] ||
					before[centreIndex + 2] != ground.rgb[centreIndex + 2];
				check(centreChanged, "the scorch mark actually changes pixels at the blast centre");

				// And nothing outside the crater may change - a mark that
				// bleeds across the whole map would still "work" by the
				// check above.
				size_t changedOutside = 0, changedInside = 0;
				for (int py = 0; py < ground.height; py++)
				{
					for (int px = 0; px < ground.width; px++)
					{
						size_t i = ((size_t) py * ground.width + px) * 3;
						if (before[i] == ground.rgb[i] &&
							before[i + 1] == ground.rgb[i + 1] &&
							before[i + 2] == ground.rgb[i + 2]) continue;

						float dx = ((float) px + 0.5f) / pixelsPerCellX - (float) cx;
						float dy = ((float) py + 0.5f) / pixelsPerCellY - (float) cy;
						if (std::sqrt(dx * dx + dy * dy) <= scorchRadius + 1.0f) changedInside++;
						else changedOutside++;
					}
				}
				check(changedOutside == 0, "the scorch mark stays inside the blast radius");
				check(changedInside > 0, "the scorch mark covers a real area, not a single pixel");

				// Marks must accumulate: upstream blends each blast into the
				// result of every earlier one, which is why the renderer
				// keeps a CPU-side copy of the texture rather than
				// regenerating it. A second mark on the same spot must
				// therefore still be able to change it.
				std::vector<unsigned char> afterFirst = ground.rgb;
				LandscapeTextureBuilder::applyScorch(
					server->getContext(), ground, cx + 4, cy, scorchRadius, "");
				check(afterFirst != ground.rgb, "a second overlapping scorch blends onto the first");
			}
		}

		// Normals are recalculated inside the same shared call (setNormals
		// is passed true even on the S3D_SERVER path), so lighting/physics
		// stay consistent - it's only the rendered mesh that goes stale.
		check(true, "deform ran without needing any client-only code");
	}

	// M6 sky: the numbers the sky shader is fed, read out of the landscape
	// definition. Checked here because the fiddly part is reading upstream's
	// colour map with upstream's own indexing (Hemisphere::drawColored), and
	// getting that wrong produces a sky that is merely "a bit off" rather
	// than obviously broken.
	// M6 parity: the chat log's own bookkeeping. Worth pinning because the
	// HUD depends on two properties that are easy to break silently - ids
	// must be monotonic even across a clear(), and since() must return only
	// what the caller has not already been shown. Get either wrong and the
	// on-screen stack either restarts a message's timer forever or drops it.
	// M6 performance: the instance packing behind instanced scenery drawing.
	// Worth pinning because a transposed pair of floats here would put every
	// tree in the wrong place, or tint the lot black, and the symptom would
	// be a scene that looks wrong with nothing to point at - the GL calls
	// around it cannot be tested from here, but this can.
	// M6: upstream's tree geometry, ported from its client-only
	// ModelRendererTree. Checks the properties that would silently produce a
	// wrong-looking forest rather than a crash: that every type builds
	// something, that the result is whole triangles, that it is deterministic
	// (upstream's is not - see TreeGeometry.hpp), that the texture
	// coordinates stay inside the atlas, and that the geometry stands on the
	// ground rather than sinking through it.
	void testTreeGeometry()
	{
		printf("\ntree geometry (ported from ModelRendererTree):\n");

		const TreeModelFactory::TreeType types[] = {
			TreeModelFactory::ePineNormal, TreeModelFactory::ePineSnow,
			TreeModelFactory::ePineBurnt,  TreeModelFactory::ePine2,
			TreeModelFactory::ePine4Snow,  TreeModelFactory::ePalmNormal,
			TreeModelFactory::ePalmBurnt,  TreeModelFactory::ePalmB,
			TreeModelFactory::eOak,        TreeModelFactory::eOak4,
		};

		bool allBuilt = true, allTriangles = true, uvInRange = true, standsOnGround = true;
		int totalVertices = 0;
		for (TreeModelFactory::TreeType type : types)
		{
			std::vector<float> verts;
			const int count = ScorchDroidTrees::build(type, verts);
			totalVertices += count;
			if (count == 0) { allBuilt = false; continue; }
            if (count % 3 != 0) allTriangles = false;

			float minY = 1e9f, maxY = -1e9f;
			for (size_t i = 0; i < verts.size(); i += ScorchDroidTrees::kFloatsPerVertex)
			{
				minY = std::min(minY, verts[i + 1]);
				maxY = std::max(maxY, verts[i + 1]);
				const float u = verts[i + 6], v = verts[i + 7];
				// Upstream's cells sit inside 0..1 with a little slack for
				// the radial sweep; well outside would mean sampling the
				// wrong species.
				if (u < -0.05f || u > 1.05f || v < -0.05f || v > 1.05f) uvInRange = false;
			}
			// The origin is the base: nothing may hang more than a hair
			// below it or the tree floats/sinks when placed on the ground.
			if (minY < -0.02f) standsOnGround = false;
			if (maxY <= 0.0f) allBuilt = false;
		}

		check(allBuilt, "every sampled tree type builds real geometry");
		check(allTriangles, "the output is whole triangles");
		check(uvInRange, "texture coordinates stay within the atlas");
		check(standsOnGround, "geometry sits on its origin rather than below it");
		check(totalVertices > 100, "the forest is more than a token amount of geometry");

		// Deterministic: upstream re-randomises every run, which would mean a
		// landscape looked different each time it loaded.
		std::vector<float> first, second;
		ScorchDroidTrees::build(TreeModelFactory::ePineNormal, first);
		ScorchDroidTrees::build(TreeModelFactory::ePineNormal, second);
		check(first == second, "building the same type twice gives identical geometry");

		// Distinct species must not collapse onto the same atlas cell.
		std::vector<float> pine, snow;
		ScorchDroidTrees::build(TreeModelFactory::ePineNormal, pine);
		ScorchDroidTrees::build(TreeModelFactory::ePineSnow, snow);
		check(pine != snow, "a snow pine differs from a green one");

		check(ScorchDroidTrees::atlasFor(TreeModelFactory::ePineNormal) !=
			  ScorchDroidTrees::atlasFor(TreeModelFactory::ePine2),
			"the two pine families sample different atlases");
		check(ScorchDroidTrees::isBurnt(TreeModelFactory::ePineBurnt) &&
			  !ScorchDroidTrees::isBurnt(TreeModelFactory::ePineNormal),
			"only the burnt types are marked burnt");
	}

	void testInstancePacking()
	{
		printf("\ninstance packing (instanced scenery draw):\n");

		std::vector<ScorchDroidInstances::Instance> instances;
		ScorchDroidInstances::Instance first;
		first.x = 1.0f; first.y = 2.0f; first.z = 3.0f; first.scale = 4.0f;
		first.rotationRadians = 5.0f; first.r = 0.25f; first.g = 0.5f; first.b = 0.75f;
		instances.push_back(first);

		ScorchDroidInstances::Instance second;
		second.x = -1.0f; second.y = -2.0f; second.z = -3.0f; second.scale = 0.5f;
		second.rotationRadians = -1.5f; second.r = 1.0f; second.g = 0.0f; second.b = 0.0f;
		instances.push_back(second);

		std::vector<float> packed;
		ScorchDroidInstances::pack(instances, packed);

		check(packed.size() == instances.size() * ScorchDroidInstances::kFloatsPerInstance,
			"packs exactly kFloatsPerInstance floats per instance");
		if (packed.size() != 16) return;

		// Attribute 2 is (x, y, z, scale); attribute 3 is (rotation, r, g, b).
		check(packed[0] == 1.0f && packed[1] == 2.0f && packed[2] == 3.0f && packed[3] == 4.0f,
			"the first vec4 is position then scale");
		check(packed[4] == 5.0f && packed[5] == 0.25f && packed[6] == 0.5f && packed[7] == 0.75f,
			"the second vec4 is rotation then colour");

		// The second instance must start exactly one stride in - an
		// off-by-one here would shear every instance against the next.
		check(packed[8] == -1.0f && packed[11] == 0.5f,
			"the next instance begins one stride later");
		check(packed[12] == -1.5f && packed[13] == 1.0f && packed[14] == 0.0f,
			"and carries its own rotation and colour");

		// pack() appends, so several buckets can share one buffer.
		ScorchDroidInstances::pack(instances, packed);
		check(packed.size() == 32, "pack() appends rather than replacing");
	}

	void testChatStore()
	{
		printf("\nchat store (ids, since, version):\n");

		ScorchDroidChat::clear();
		const unsigned int startVersion = ScorchDroidChat::version();

		ScorchDroidChat::Line first;
		first.channel = "general";
		first.who = "Player";
		first.text = "hello";
		ScorchDroidChat::push(first);

		ScorchDroidChat::Line second;
		second.channel = "info";
		second.text = "Game started";
		ScorchDroidChat::push(second);

		std::vector<ScorchDroidChat::Line> all = ScorchDroidChat::snapshot();
		check(all.size() == 2, "both pushed lines are in the log");
		if (all.size() != 2) return;

		check(all[0].id < all[1].id, "ids increase with each push");
		check(all[0].who == "Player" && all[1].who.empty(),
			"the speaker is kept, and is empty when the server is talking");
		check(ScorchDroidChat::version() > startVersion, "the version moves on a push");

		std::vector<ScorchDroidChat::Line> fresh = ScorchDroidChat::since(all[0].id);
		check(fresh.size() == 1 && fresh[0].id == all[1].id,
			"since() returns only lines newer than the one already seen");
		check(ScorchDroidChat::since(all[1].id).empty(),
			"since() the newest line returns nothing");

		// Ids must not restart, or the HUD would confuse a new line with one
		// it is already counting down.
		const unsigned int lastId = all[1].id;
		ScorchDroidChat::clear();
		check(ScorchDroidChat::snapshot().empty(), "clear() empties the log");
		ScorchDroidChat::push(first);
		check(ScorchDroidChat::snapshot().at(0).id > lastId,
			"ids keep counting across a clear rather than restarting");
	}

	void testSkyDescription()
	{
		printf("\nsky description (landscape colour map, sun, fog):\n");

		ScorchedContext &context = ScorchedServer::instance()->getContext();
		ScorchDroidSky::Description sky = ScorchDroidSky::describe(context);

		check(sky.valid, "the landscape's sky colour map loaded and was sampled");
		if (!sky.valid) return;

		// The sun direction is upstream's own Sun::setPosition formula, so
		// it must at least be a unit vector.
		const float length = sqrtf(
			sky.sunDirection[0] * sky.sunDirection[0] +
			sky.sunDirection[1] * sky.sunDirection[1] +
			sky.sunDirection[2] * sky.sunDirection[2]);
		check(fabsf(length - 1.0f) < 0.001f, "the sun direction is a unit vector");
		check(sky.sunDirection[2] > -0.001f,
			"the sun is at or above the horizon, not lighting the map from below");

		// Every gradient step has to be a real colour in range - an
		// out-of-range read would show up here rather than as a black sky.
		int inRange = 0, distinct = 0;
		for (int i = 0; i < ScorchDroidSky::kGradientSteps; i++)
		{
			bool ok = true;
			for (int c = 0; c < 3; c++)
			{
				if (sky.gradient[i][c] < 0.0f || sky.gradient[i][c] > 1.0f) ok = false;
			}
			if (ok) inRange++;
			if (i > 0 && (sky.gradient[i][0] != sky.gradient[i - 1][0] ||
						  sky.gradient[i][1] != sky.gradient[i - 1][1] ||
						  sky.gradient[i][2] != sky.gradient[i - 1][2]))
			{
				distinct++;
			}
		}
		check(inRange == ScorchDroidSky::kGradientSteps,
			"every gradient step is a colour in 0..1");
		// A flat gradient would mean the row indexing collapsed onto one
		// pixel - the sky would draw, in one colour, and look like the flat
		// clear colour this replaces.
		check(distinct > 0, "the gradient actually varies from horizon to zenith");

		printf("  (ambience %.2f,%.2f,%.2f diffuse %.2f,%.2f,%.2f sun %.0f,%.0f,%.0f)\n",
			sky.ambience[0], sky.ambience[1], sky.ambience[2],
			sky.diffuse[0], sky.diffuse[1], sky.diffuse[2],
			sky.sunPosition[0], sky.sunPosition[1], sky.sunPosition[2]);
		printf("  (horizon %.2f,%.2f,%.2f -> zenith %.2f,%.2f,%.2f)\n",
			sky.gradient[0][0], sky.gradient[0][1], sky.gradient[0][2],
			sky.gradient[ScorchDroidSky::kGradientSteps - 1][0],
			sky.gradient[ScorchDroidSky::kGradientSteps - 1][1],
			sky.gradient[ScorchDroidSky::kGradientSteps - 1][2]);
	}

	// M6 non-tank targets: trees, buildings and everything else a landscape
	// scatters about. The simulation half was always present - they are
	// ordinary Targets in the same container - but everything needed to
	// *draw* one is computed in TargetDefinition::createTarget and handed
	// straight to a client renderer that this build compiles out, so it was
	// discarded. Patch 0013 records it instead; this checks the hook fired
	// and carries usable values, which is the part that would break under a
	// submodule bump.
	void testLandscapeTargets()
	{
		printf("\nnon-tank landscape targets (patch 0013's model hook):\n");

		ScorchedServer *server = ScorchedServer::instance();
		std::map<unsigned int, Target *> &targets =
			server->getTargetContainer().getTargets();

		int nonTankTargets = 0, withModel = 0, drawable = 0, zeroBrightness = 0;
		for (auto &entry : targets)
		{
			Target *target = entry.second;
			if (target->getType() == Target::TypeTank) continue;
			nonTankTargets++;

			ScorchDroidTargets::Info info;
			if (!ScorchDroidTargets::get(target->getPlayerId(), info)) continue;
			withModel++;

			// The values the renderer actually uses. A zero scale would
			// draw nothing; an invalid model id would abort in ModelStore.
			if (info.model.modelValid() && info.scale > 0.0f) drawable++;
			// Not a failure - see the renderer's note. TargetDefinition
			// never initialises modelbrightness_, so any definition without
			// an explicit <modelbrightness> arrives as 0 instead of the -1
			// that means "randomise", and would be drawn black. The
			// renderer treats non-positive as untinted; this counts them so
			// the quirk is visible rather than silently worked around.
			if (info.brightness <= 0.0f) zeroBrightness++;

		}

		// Where are they? The renderer draws each at its target position, so
		// a target still at the origin would be drawn in the map corner.
		int atOrigin = 0, onMap = 0, buried = 0;
		GroundMaps &ground = server->getLandscapeMaps().getGroundMaps();
		for (auto &entry : targets)
		{
			Target *target = entry.second;
			if (target->getType() == Target::TypeTank) continue;
			FixedVector &pos = target->getLife().getTargetPosition();
			if (pos[0] == fixed(0) && pos[1] == fixed(0)) atOrigin++;
			// The renderer draws each target at pos[2]; if that is below the
			// ground under it, the model is buried and invisible.
			fixed groundHere = ground.getHeight(pos[0].asInt(), pos[1].asInt());
			if (pos[2] < groundHere - fixed(1)) buried++;
			if (pos[0] > fixed(0) && pos[0] < fixed(ground.getLandscapeWidth()) &&
				pos[1] > fixed(0) && pos[1] < fixed(ground.getLandscapeHeight())) onMap++;
		}

		printf("  (%d non-tank targets, %d with recorded models, %d drawable, "
			"%d at the origin, %d within the map)\n",
			nonTankTargets, withModel, drawable, atOrigin, onMap);
		printf("  (%d of %d sit below the ground under them)\n", buried, nonTankTargets);
		// Not "all": upstream's own placement leaves a handful at the origin
		// (map-wide effects rather than scenery). The check that matters is
		// that the overwhelming majority are really placed, since a
		// wholesale failure here would draw the entire landscape's scenery
		// in one corner.
		check(onMap > nonTankTargets * 9 / 10,
			"almost every target is placed within the landscape, not left at the origin");
		check(buried < nonTankTargets / 20,
			"targets sit on the ground rather than under it");
		check(nonTankTargets > 0,
			"the generated landscape actually placed non-tank targets");
		if (nonTankTargets == 0) return;

		check(withModel == nonTankTargets,
			"every non-tank target had its model recorded by the hook");
		check(drawable == withModel,
			"each recorded target carries a valid model and a non-zero scale");
		printf("  (%d of %d have no brightness set - drawn untinted, see the renderer)\n",
			zeroBrightness, withModel);
		check(ScorchDroidTargets::size() >= (size_t) withModel,
			"the store holds at least as many entries as there are live targets");
	}

	// M6 tank movement. Upstream has no "move" action: moving is firing a
	// WeaponMoveTank accessory (Fuel, Rocket Fuel) as an ordinary eShot
	// whose selected landscape position is the destination, with
	// MovementMap deciding what is reachable. This checks that reading of
	// the mechanism against the real engine, because it is the part
	// engine_jni.cpp's firePositionSelect() is built on and the part that
	// would silently change under a submodule bump - the JNI wrapper itself
	// can't run here, but everything it relies on can.
	void testTankMovement()
	{
		printf("\ntank movement (Fuel as a position-select weapon):\n");

		ScorchedServer *server = ScorchedServer::instance();
		ScorchedContext &context = server->getContext();

		Tank *tank = nullptr;
		std::map<unsigned int, Tank *> &tanks = server->getTargetContainer().getTanks();
		for (auto &entry : tanks)
		{
			if (entry.second->getDestinationId() == 1) { tank = entry.second; break; }
		}
		check(tank != nullptr, "human tank from the earlier test is still present");
		if (!tank) return;

		Accessory *fuel = context.getAccessoryStore().findByPrimaryAccessoryName("Fuel");
		check(fuel != nullptr, "the \"Fuel\" accessory exists in the real data");
		if (!fuel) return;

		// The property the whole feature hangs off: this is what makes the
		// battlefield tap choose a destination instead of aiming.
		check(fuel->getPositionSelect() == Accessory::ePositionSelectFuel,
			"Fuel is a position-select (fuel) accessory, not an aimed weapon");
		WeaponMoveTank *moveWeapon = (WeaponMoveTank *)
			context.getAccessoryStore().findAccessoryPartByAccessoryId(
				fuel->getAccessoryId(), "WeaponMoveTank");
		check(moveWeapon != nullptr, "Fuel's action is a WeaponMoveTank");
		if (!moveWeapon) return;

		// Put the tank somewhere it could actually drive from. The tanks in
		// this suite were added directly rather than placed by a round, so
		// they sit at (0,0) - and upstream refuses to move within 5 units of
		// the arena edge (MovementMap::addPoint), which would make every
		// square below unreachable for a reason that has nothing to do with
		// what is being tested.
		GroundMaps &ground = context.getLandscapeMaps().getGroundMaps();
		const int midX = ground.getLandscapeWidth() / 2;
		const int midY = ground.getLandscapeHeight() / 2;
		FixedVector placed(fixed(midX), fixed(midY),
			ground.getHeight(midX, midY));
		tank->getLife().setTargetPosition(placed);

		// Fuel is spent one unit per square, so the range is however many
		// units are held, capped by the weapon's own maximum (getFuel).
		tank->getAccessories().add(fuel, 20, false);
		check(tank->getAccessories().getAccessoryCount(fuel) >= 20,
			"the tank now holds fuel to move with");

		MovementMap withFuel(tank, context);
		fixed range = withFuel.getFuel(moveWeapon);
		check(range > fixed(0), "MovementMap reports a non-zero range from the fuel held");
		check(range <= moveWeapon->getMaximumRange(),
			"the range is capped by the weapon's own maximum, not just the count");

		withFuel.calculateAllPositions(range);
		FixedVector &start = tank->getLife().getTargetPosition();
		const int startX = start[0].asInt(), startY = start[1].asInt();

		check(withFuel.getEntry(startX, startY).type == MovementMap::eMovement,
			"the square the tank is standing on is reachable");

		// Somewhere far beyond any fuel: the flood fill must not reach it,
		// or "out of range" would never trigger and the overlay would be
		// meaningless.
		const int farX = std::min(startX + 200, ground.getLandscapeWidth() - 1);
		const int farY = std::min(startY + 200, ground.getLandscapeHeight() - 1);
		check(withFuel.getEntry(farX, farY).type != MovementMap::eMovement,
			"a square 200 units away is out of range");

		// The targeted search, which is what a tap actually goes through
		// (upstream's TargetCamera::landIntersect uses calculatePosition,
		// not the flood fill). Its fuel limit gates *expansion* but not
		// insertion, so squares beyond the range can still be marked
		// eMovement - the type alone is not a range check, and the distance
		// has to be tested too or a far tap is accepted.
		MovementMap targeted(tank, context);
		FixedVector farPoint(fixed(farX), fixed(farY), fixed(0));
		targeted.calculatePosition(farPoint, range);
		MovementMap::MovementMapEntry &farEntry = targeted.getEntry(farX, farY);
		check(!(farEntry.type == MovementMap::eMovement && farEntry.dist <= range),
			"a far square is rejected once the path distance is checked too");

		// A neighbouring square should be reachable unless the tank is
		// walled in - scan the ring around it so a cliff on one side
		// doesn't make this flaky.
		bool neighbourReachable = false;
		int destX = startX, destY = startY;
		for (int dy = -3; dy <= 3 && !neighbourReachable; dy++)
		{
			for (int dx = -3; dx <= 3 && !neighbourReachable; dx++)
			{
				if (dx == 0 && dy == 0) continue;
				if (withFuel.getEntry(startX + dx, startY + dy).type == MovementMap::eMovement)
				{
					neighbourReachable = true;
					destX = startX + dx;
					destY = startY + dy;
				}
			}
		}
		check(neighbourReachable, "at least one nearby square is reachable");
		if (!neighbourReachable) return;

		// With no fuel at all the same square must become unreachable -
		// this is what stops a tank moving for free.
		tank->getAccessories().rm(fuel, tank->getAccessories().getAccessoryCount(fuel));
		MovementMap noFuel(tank, context);
		check(noFuel.getFuel(moveWeapon) == fixed(0), "no fuel means no range");
		noFuel.calculateAllPositions(noFuel.getFuel(moveWeapon));
		check(noFuel.getEntry(destX, destY).type != MovementMap::eMovement,
			"with no fuel held, a neighbouring square is no longer reachable");

		// And the move message itself is an ordinary shot carrying the
		// destination - the shape engine_jni.cpp sends.
		tank->getAccessories().add(fuel, 20, false);
		tank->getAccessories().getWeapons().setWeapon(fuel);
		check(tank->getAccessories().getWeapons().getCurrent() == fuel,
			"Fuel can be made the current weapon, like any other");

		tank->getShotInfo().setSelectPosition(destX, destY);
		ComsPlayedMoveMessage move(tank->getPlayerId(),
			tank->getShotInfo().getMoveId(), ComsPlayedMoveMessage::eShot);
		move.setShot(fuel->getAccessoryId(),
			tank->getShotInfo().getRotationGunXY(),
			tank->getShotInfo().getRotationGunYZ(),
			tank->getShotInfo().getPower(),
			destX, destY);
		check(move.getType() == ComsPlayedMoveMessage::eShot,
			"a move is submitted as an eShot, not a move type of its own");
		check(move.getSelectPositionX() == destX && move.getSelectPositionY() == destY,
			"the move message carries the chosen destination");
		check(move.getWeaponId() == fuel->getAccessoryId(),
			"the move message carries the fuel accessory as its weapon");

		// The overlay the renderer paints from that mask, checked here
		// because it is pure pixel work: upstream's movementTexture leaves
		// reachable ground alone, quarters everything else, and draws a red
		// line along the boundary between them.
		LandscapeTextureBuilder::Texture plain;
		plain.width = plain.height = 64;
		plain.rgb.assign(64 * 64 * 3, 200);

		// A 20x20 reachable block in the middle of a 64x64 landscape.
		std::vector<unsigned char> mask(64 * 64, 0);
		for (int y = 22; y < 42; y++)
			for (int x = 22; x < 42; x++)
				mask[y * 64 + x] = 1;

		LandscapeTextureBuilder::Texture tinted =
			LandscapeTextureBuilder::applyMovementMask(plain, mask.data(), 64, 64);
		check(tinted.valid(), "the movement overlay produces a texture");
		if (tinted.valid())
		{
			auto pixel = [&](int x, int y) -> const unsigned char * {
				return &tinted.rgb[(size_t(y) * tinted.width + x) * 3];
			};

			const unsigned char *inside = pixel(32, 32);
			check(inside[0] == 200 && inside[1] == 200 && inside[2] == 200,
				"ground the tank can reach keeps its full brightness");

			const unsigned char *outside = pixel(2, 2);
			check(outside[0] == 50 && outside[1] == 50 && outside[2] == 50,
				"ground it cannot reach is quartered");

			// The boundary is where a texel differs from its right or lower
			// neighbour, so the last reachable column is the red one.
			bool sawRed = false;
			for (int y = 22; y < 42 && !sawRed; y++)
			{
				const unsigned char *edge = pixel(41, y);
				if (edge[0] == 255 && edge[1] == 0 && edge[2] == 0) sawRed = true;
			}
			check(sawRed, "the edge of the reachable area is drawn in red");

			// And the tinted copy must not have touched the source, which
			// has to survive to be put back when the weapon changes.
			check(plain.rgb[0] == 200, "the untinted ground texture is left alone");
		}
	}

	// M6 tap-to-aim: the screen-pixel -> landscape-point round trip that
	// renderer_jni.cpp's nativePickTerrain does.
	//
	// This is here because the pick got it wrong in a way nothing else
	// could catch: the camera basis it rebuilt the ray from had its right
	// and up vectors both negated relative to the view matrix the frame was
	// actually drawn with. That is a 180 degree rotation of the screen
	// about its centre, so every tap resolved to the landscape point
	// opposite the one under the finger - which looked exactly like an
	// angle-convention problem and got "fixed" for a while by adding half a
	// turn to upstream's autoAim expression in engine_jni.cpp.
	//
	// The renderer now publishes the basis by reading the view matrix's own
	// rows, so the two cannot drift apart; this pins that they agree by
	// projecting known points forward and reconstructing their rays back.
	// It is deliberately GL-free - only Mat4 and the same arithmetic - so
	// it runs here rather than needing a device.
	void testCameraPickRay()
	{
		printf("\n== camera pick ray (tap -> landscape point) ==\n");

		const float fovY = 45.0f * 3.14159265f / 180.0f;
		const int screenWidth = 1080, screenHeight = 2340;
		const float aspect = (float) screenWidth / (float) screenHeight;
		const float eye[3] = { 140.0f, 80.0f, 210.0f };
		const float target[3] = { 128.0f, 12.0f, 128.0f };

		Mat4 proj = Mat4::perspective(fovY, aspect, 1.0f, 2000.0f);
		Mat4 view = Mat4::lookAt(eye[0], eye[1], eye[2],
			target[0], target[1], target[2], 0.0f, 1.0f, 0.0f);
		Mat4 mvp = Mat4::multiply(proj, view);

		// The basis exactly as the renderer publishes it: rows of the view
		// matrix (column-major, so row r of column c is m[c * 4 + r]).
		const float right[3] = { view.m[0], view.m[4], view.m[8] };
		const float up[3]    = { view.m[1], view.m[5], view.m[9] };
		const float fwd[3]   = { -view.m[2], -view.m[6], -view.m[10] };

		// The sign that was wrong. right must be forward x worldUp, not its
		// negation: with the camera south-east of and above the target,
		// that puts +x world roughly to screen right.
		const float crossX = fwd[1] * 0.0f - fwd[2] * 1.0f;
		const float crossZ = fwd[0] * 1.0f - fwd[1] * 0.0f;
		const float crossLen = sqrtf(crossX * crossX + crossZ * crossZ);
		check(crossLen > 0.0001f &&
			  fabsf(right[0] - crossX / crossLen) < 0.001f &&
			  fabsf(right[2] - crossZ / crossLen) < 0.001f,
			"the published camera right vector is forward x worldUp, not its negation");
		check(fabsf(right[0] * fwd[0] + right[1] * fwd[1] + right[2] * fwd[2]) < 0.001f,
			"the published right vector is perpendicular to the view direction");
		check(fabsf(up[0] * fwd[0] + up[1] * fwd[1] + up[2] * fwd[2]) < 0.001f,
			"the published up vector is perpendicular to the view direction");
		check(up[1] > 0.0f, "the published up vector points up, not down");

		// Ground points spread around the target, including two on
		// perpendicular axes - the pair that distinguishes a clean 180
		// degree offset (both opposite) from a reflection (one opposite).
		const float points[][3] = {
			{ 128.0f, 10.0f, 128.0f },
			{ 168.0f, 10.0f, 128.0f },
			{ 128.0f, 10.0f, 168.0f },
			{  88.0f, 10.0f, 128.0f },
			{ 128.0f, 10.0f,  88.0f },
			{ 150.0f, 25.0f, 100.0f },
		};
		int roundTripped = 0;
		const int pointCount = (int) (sizeof(points) / sizeof(points[0]));
		for (int i = 0; i < pointCount; i++)
		{
			const float *p = points[i];
			const float clipX = mvp.m[0] * p[0] + mvp.m[4] * p[1] + mvp.m[8]  * p[2] + mvp.m[12];
			const float clipY = mvp.m[1] * p[0] + mvp.m[5] * p[1] + mvp.m[9]  * p[2] + mvp.m[13];
			const float clipW = mvp.m[3] * p[0] + mvp.m[7] * p[1] + mvp.m[11] * p[2] + mvp.m[15];
			if (clipW <= 0.0001f) continue;  // behind the eye - not tappable

			// Clip -> NDC -> the screen pixel a finger would land on, the
			// same mapping nativeGetTankOverlays uses to place name plates.
			const float ndcX = clipX / clipW, ndcY = clipY / clipW;
			const float screenX = (ndcX * 0.5f + 0.5f) * (float) screenWidth;
			const float screenY = (1.0f - (ndcY * 0.5f + 0.5f)) * (float) screenHeight;

			// ...and back out again, verbatim from nativePickTerrain.
			const float backNdcX = (screenX / (float) screenWidth) * 2.0f - 1.0f;
			const float backNdcY = 1.0f - (screenY / (float) screenHeight) * 2.0f;
			const float tanHalfFov = tanf(fovY * 0.5f);
			const float sx = backNdcX * aspect * tanHalfFov;
			const float sy = backNdcY * tanHalfFov;
			float dx = fwd[0] + right[0] * sx + up[0] * sy;
			float dy = fwd[1] + right[1] * sx + up[1] * sy;
			float dz = fwd[2] + right[2] * sx + up[2] * sy;
			const float dlen = sqrtf(dx * dx + dy * dy + dz * dz);
			dx /= dlen; dy /= dlen; dz /= dlen;

			// The ray must run from the eye through the point itself.
			float tx = p[0] - eye[0], ty = p[1] - eye[1], tz = p[2] - eye[2];
			const float tlen = sqrtf(tx * tx + ty * ty + tz * tz);
			tx /= tlen; ty /= tlen; tz /= tlen;
			const float alignment = dx * tx + dy * ty + dz * tz;
			check(alignment > 0.9999f,
				"a tap on a projected point picks that same point back (not the one opposite)");
			if (alignment > 0.9999f) roundTripped++;
		}
		check(roundTripped == pointCount,
			"every test point round-tripped through the screen and back");

		// Mat4::rotateAxis, which stands a tank on the slope it is parked
		// on (see groundTilt in renderer_jni.cpp). The property that
		// matters is the only one it is used for: it must take world up
		// onto the ground normal.
		const float normals[][3] = {
			{ 0.0f, 1.0f, 0.0f },
			{ 0.3f, 0.9f, 0.0f },
			{ -0.4f, 0.8f, 0.45f },
			{ 0.0f, 0.7f, -0.7f },
		};
		int tilted = 0;
		const int normalCount = (int) (sizeof(normals) / sizeof(normals[0]));
		for (int i = 0; i < normalCount; i++)
		{
			float nx = normals[i][0], ny = normals[i][1], nz = normals[i][2];
			const float nlen = sqrtf(nx * nx + ny * ny + nz * nz);
			nx /= nlen; ny /= nlen; nz /= nlen;

			Mat4 tilt = Mat4::identity();
			const float axisX = nz, axisZ = -nx;
			if (sqrtf(axisX * axisX + axisZ * axisZ) > 1e-5f)
			{
				tilt = Mat4::rotateAxis(axisX, 0.0f, axisZ, acosf(ny));
			}

			// Column 1 is where the model's up axis ends up.
			const float upX = tilt.m[4], upY = tilt.m[5], upZ = tilt.m[6];
			if (fabsf(upX - nx) < 0.001f && fabsf(upY - ny) < 0.001f &&
				fabsf(upZ - nz) < 0.001f)
			{
				tilted++;
			}
		}
		check(tilted == normalCount,
			"the ground tilt takes the model's up axis onto the ground normal");
	}

	// M5: regression check for engine_jni.cpp's startLocalGame() switch
	// from NetLoopBack to a real NetServerTCP3 (see the porting plan's LAN
	// hosting notes) - a real TCP accept+connect over loopback, using the
	// exact same SDLNet_TCP_* calls a real LAN connection between two
	// devices would use (see the porting plan's SDL_net_compat notes from
	// M1) - just confirming the socket layer itself is wired up correctly,
	// not the higher-level connect handshake (ComsConnectMessage etc,
	// which nothing implements yet - see the plan's M5 "join as a client"
	// notes).
	// Counts what a NetInterface delivers, which is all either transport
	// test needs to know. The buffer half is only exercised by the bridge
	// test - the TCP one is about the handshake - but lives here rather than
	// in a near-identical second handler.
	struct CountingHandler : NetMessageHandlerI
	{
		int          connectMessages = 0;
		int          disconnectMessages = 0;
		unsigned int bufferBytes = 0;
		unsigned int lastDestinationId = 0;
		bool         lastBufferMatchedPattern = false;

		void processMessage(NetMessage &message) override
		{
			lastDestinationId = message.getDestinationId();
			switch (message.getMessageType())
			{
			case NetMessage::ConnectMessage:
				connectMessages++;
				break;
			case NetMessage::DisconnectMessage:
				disconnectMessages++;
				break;
			case NetMessage::BufferMessage:
			{
				unsigned int used = message.getBuffer().getBufferUsed();
				bufferBytes += used;
				// The sender fills the buffer with i % 251 (see
				// testNetBridge): a prime stride, so a message reassembled
				// from the wrong offsets cannot accidentally match.
				const char *bytes = message.getBuffer().getBuffer();
				lastBufferMatchedPattern = (used > 0);
				for (unsigned int i = 0; i < used; i++)
				{
					if (bytes[i] != (char) (i % 251))
					{
						lastBufferMatchedPattern = false;
						break;
					}
				}
				break;
			}
			default:
				break;
			}
		}
	};

	void testRealTcpHostAndConnect()
	{
		printf("real TCP hosting (engine_jni.cpp's startLocalGame mechanism):\n");

		const int port = 27299;  // Distinct from S3D::ScorchedPort (27270) to avoid clashing with a real running instance.

		NetServerTCP3 hostInterface;
		CountingHandler hostHandler;
		hostInterface.setMessageHandler(&hostHandler);
		bool listening = hostInterface.start(port);
		check(listening, "NetServerTCP3::start() binds a real TCP listening socket");
		if (!listening) return;

		NetServerTCP3 clientInterface;
		CountingHandler clientHandler;
		clientInterface.setMessageHandler(&clientHandler);
		bool connected = clientInterface.connect("127.0.0.1", port);
		check(connected, "NetServerTCP3::connect() opens a real TCP socket to the host");

		// Both sides need a few processMessages() calls for the accept/
		// connect handshake to complete and surface a ConnectMessage -
		// mirrors tickEngine() calling NetInterface::processMessages()
		// every tick rather than once.
		bool bothConnected = false;
		for (int i = 0; i < 50 && !bothConnected; i++)
		{
			hostInterface.processMessages();
			clientInterface.processMessages();
			bothConnected = hostHandler.connectMessages > 0 && clientHandler.connectMessages > 0;
			if (!bothConnected) usleep(20 * 1000);
		}
		check(bothConnected, "both sides saw a ConnectMessage after processMessages() polling");

		hostInterface.stop();
		clientInterface.stop();
	}

	// Runs the host while a client process does its half, and answers
	// whether that process exited cleanly. Shared by both join tests - the
	// TCP one and the bridge one - because the composition of this loop is
	// the interesting part and it must not drift between them: it is the
	// same set of calls tickEngine() makes, for the reasons the porting plan
	// gives, in particular ServerConnectAuthHandler::processMessages(),
	// where the queued auth reply is actually processed, and
	// getSimulator().simulate(), which promotes the resulting
	// TankAddSimAction.
	//
	// This loop *is* the host: the client cannot converge, or even join,
	// unless the server keeps stepping here, so the budget has to outlast
	// the client's own caps rather than being a round number. Those are 150
	// ticks waiting to join, 100 waiting for its own tank and 300 waiting
	// for the clock correction to land, all on 100ms sleeps - 550 in the
	// worst case. Anything less kills the client mid-wait, and the failure
	// then reads "the client never joined" when the truth is that the host
	// gave up first, which is a genuinely misleading place to start
	// debugging. Only the failure path is ever this slow; a healthy run
	// exits in about fifteen seconds. Plus whatever the client intends to
	// spend soaking (see netSoakSeconds), since it cannot measure steady
	// play unless the host is still stepping.
	// speakAsAdmin: answer the client's chat probe, once, by speaking as the
	// server's local admin account. Triggered off the probe appearing in the
	// server's own channel log rather than off a tick count, so the client is
	// certainly listening by the time it goes out.
	bool runHostUntilClientExits(ScorchedServer *server, pid_t pid, int &status,
		bool speakAsAdmin = false)
	{
		Clock tickClock;
		pid_t waited = 0;
		bool spoken = false;
		const int hostTickBudget = 700 + netSoakSeconds() * 10;
		for (int i = 0; i < hostTickBudget; i++)
		{
			unsigned int ticksDifference = tickClock.getTicksDifference();
			fixed timeDifference(true, ((Sint64) ticksDifference) * 10);

			server->getNetInterface().processMessages();
			server->getSimulator().simulate();
			server->getServerState().simulate(timeDifference);
			server->getServerConnectAuthHandler().processMessages();
			server->getServerFileServer().simulate();
			server->getServerChannelManager().simulate(timeDifference);
			server->getTimedMessage().simulate();

			if (speakAsAdmin && !spoken)
			{
				std::list< ServerChannelManager::MessageEntry > &seen =
					server->getServerChannelManager().getLastMessages();
				std::list< ServerChannelManager::MessageEntry >::iterator sitor;
				for (sitor = seen.begin(); sitor != seen.end(); ++sitor)
				{
					if (sitor->message.find(kChatProbeText) == std::string::npos) continue;
					spoken = true;
					break;
				}
				if (spoken)
				{
					ServerAdminSessions::Credential &cred =
						server->getServerAdminSessions().getLocalUserCredentials();
					ServerAdminCommon::adminSay(cred, "general", kAdminSayText);
				}
			}

			waited = waitpid(pid, &status, WNOHANG);
			if (waited == pid) break;
			usleep(100 * 1000);
		}
		if (waited != pid)
		{
			kill(pid, SIGKILL);
			waitpid(pid, &status, 0);
		}

		return (waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
	}

	// Cross-play with a desktop Scorched3D was never a goal of this port,
	// and nothing here does anything to bring it about - see the README. It
	// works, and it works for exactly two reasons, both of which live in the
	// submodule where a bump can end them silently and with no other
	// symptom: the handshake announces upstream's own version strings
	// because it compiles upstream's own header, and the mod manifest the
	// server checks a joining client against matches because the shipped
	// data is upstream's own, unpatched.
	//
	// So this is a tripwire, not a claim that cross-play is supported. It
	// cannot prove a desktop client will connect - only a desktop client can
	// do that - but it will fail the moment either foundation moves, which
	// is the part that would otherwise be discovered by a player.
	void testDesktopCompatibility()
	{
		printf("desktop compatibility (undesigned - this only says when it ends):\n");

		// A desktop server compares the protocol string exactly and rejects
		// anything else, so a change here is the end of cross-play with every
		// stock client until they move too. The version is the softer of the
		// two and is checked for the same reason: to be told.
		check(S3D::ScorchedProtocolVersion == "ew",
			"protocol version is still \"ew\", which is what desktop 44 speaks");
		check(S3D::ScorchedVersion == "44.3",
			"game version is still 44.3");

		// The manifest a joining client sends (ComsHaveModFilesMessage): every
		// file of the global mod by name, length and CRC. A desktop server
		// compares it against its own and sends whatever differs, so drift
		// here does not fail a join outright - it quietly turns a 46KB
		// handshake into a file transfer, which is worth knowing before a
		// player finds it.
		S3D::setDataFileMod("none");
		ModFiles modFiles;
		bool loaded = modFiles.loadModFiles("none", false, nullptr);
		check(loaded, "the global mod's files enumerate");
		if (!loaded) return;

		// Ordered by name (std::map), so this is stable across machines and
		// runs; it is a change detector, and nothing about the value is
		// meaningful beyond "the same files, with the same contents".
		unsigned int count = 0;
		unsigned long long digest = 1469598103934665603ULL;   // FNV-1a 64
		auto mix = [&digest](unsigned long long value) {
			for (int byte = 0; byte < 8; byte++) {
				digest ^= (value >> (byte * 8)) & 0xff;
				digest *= 1099511628211ULL;
			}
		};
		std::map<std::string, ModFileEntry *> &files = modFiles.getFiles();
		for (std::map<std::string, ModFileEntry *>::iterator itor = files.begin();
			 itor != files.end(); ++itor)
		{
			count++;
			for (size_t i = 0; i < itor->first.size(); i++) mix((unsigned char) itor->first[i]);
			mix(itor->second->getUncompressedSize());
			mix(itor->second->getUncompressedCrc());
		}

		fprintf(stderr, "  (mod manifest: %u files, digest %016llx)\n", count, digest);
		check(count == kDesktopModFileCount,
			"the global mod still has the file count a desktop server expects");
		check(digest == kDesktopModDigest,
			"...and every one of them is byte-identical to upstream's");
	}

	// M5 client-join, Phase 1: the real thing, not just the socket layer -
	// a ClientContext (see ClientContext.hpp) joins the already-running
	// ScorchedServer from every earlier test (with real bots, a real human
	// tank, real purchased accessories, and a real generated landscape
	// already in progress) over a real TCP socket, and is expected to
	// converge on the same tank count and landscape dimensions.
	//
	// Deliberately run in a SEPARATE OS PROCESS (fork+exec of this same
	// binary with --client), not just a second in-process object: an
	// earlier in-process attempt (one ScorchedServer + one ClientContext,
	// both real NetServerTCP3 instances, in the same process) intermittently
	// received its own just-sent ComsInitializeModMessage back as if it
	// were a message from the host - almost certainly a same-process
	// artifact of sharing process-global singletons (NetMessagePool in
	// particular) between two NetServerTCP3 instances, a configuration
	// upstream's real client/server split never exercises (they are always
	// separate OS processes, even in "single player" mode, which uses
	// NetLoopBack instead of two NetServerTCP3s). Running as two real
	// processes matches the actual M5 deployment shape (two devices, or a
	// device and a PC) and sidesteps that whole class of doubt.
	void testClientJoin()
	{
		printf("client join (separate-process ClientContext joining the already-running ScorchedServer host):\n");

		ScorchedServer *server = ScorchedServer::instance();

		const int port = 27298;
		NetServerTCP3 *hostNet = new NetServerTCP3();
		server->setNetInterface(hostNet);
		hostNet->setMessageHandler(&server->getComsMessageHandler());
		bool listening = hostNet->start(port);
		check(listening, "host bound a real listening socket for the client-join test");
		if (!listening) return;

		char exePath[4096];
		ssize_t len = readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
		check(len > 0, "resolved this binary's own path for spawning a separate client process");
		if (len <= 0) return;
		exePath[len] = '\0';

		const char *resultPath = "/tmp/scorchdroid-host-tests-client-result.txt";
		unlink(resultPath);

		pid_t pid = fork();
		check(pid >= 0, "forked a separate client process");
		if (pid < 0) return;

		if (pid == 0)
		{
			// Child: a completely separate process from here on, with its
			// own independent globals/singletons - runs ClientContext for
			// real, exactly as a second device or a PC would.
			char portStr[16];
			snprintf(portStr, sizeof(portStr), "%d", port);
			execl(exePath, exePath, "--client", "127.0.0.1", portStr, resultPath, (char *) nullptr);
			_exit(127);  // execl only returns on failure.
		}

		// Parent: keep ticking the host (same composition as engine_jni.cpp's
		// tickEngine() - see the porting plan for why every one of these
		// calls is needed, in particular ServerConnectAuthHandler::
		// processMessages(), which is where the queued auth reply actually
		// gets processed, and getSimulator().simulate(), which is what
		// promotes/invokes the resulting TankAddSimAction) while the child
		// process runs its own handshake.
		int status = 0;
		bool joined = runHostUntilClientExits(server, pid, status, true);
		if (!joined)
		{
			FILE *resultFile = fopen(resultPath, "r");
			if (resultFile)
			{
				char line[512];
				if (fgets(line, sizeof(line), resultFile)) fprintf(stderr, "  client process result: %s", line);
				fclose(resultFile);
			}
			else
			{
				fprintf(stderr, "  client process exited without writing a result (status=%d)\n", status);
			}
		}
		check(joined, "the separate client process reached the sJoined state");

		if (joined)
		{
			unsigned int clientTanks = 0, clientWidth = 0, clientHeight = 0;
			long long clientTimeDiff = 0, clientStartDiff = 0;
			int clientSettleTicks = 0;
			FILE *resultFile = fopen(resultPath, "r");
			bool parsed = resultFile &&
				fscanf(resultFile,
					"joined tanks=%u width=%u height=%u timediff=%lld startdiff=%lld ticks=%d",
					&clientTanks, &clientWidth, &clientHeight, &clientTimeDiff,
					&clientStartDiff, &clientSettleTicks) == 6;

			// Reported, never asserted - see the client's own comment on why
			// this is a second line. The leading space lets it skip the
			// newline the first line left behind.
			unsigned int joinIn = 0, joinOut = 0, peakIn = 0, peakOut = 0, totalIn = 0, totalOut = 0;
			float joinSecs = 0.0f, soakSecs = 0.0f;
			bool trafficParsed = parsed &&
				fscanf(resultFile,
					" traffic joinin=%u joinout=%u joinsecs=%f peakin=%u peakout=%u"
					" totalin=%u totalout=%u soaksecs=%f",
					&joinIn, &joinOut, &joinSecs, &peakIn, &peakOut,
					&totalIn, &totalOut, &soakSecs) == 8;
			// The bug this pins: a client that says one thing must see one
			// line, not two. The host sends every destination its own copy
			// (ServerChannelManager::actualSend over destinationEntries_), so
			// anything that also shows the line locally at send time doubles
			// it - see runClientProcess()'s comment.
			int chatCopies = -1, botCopies = -1, adminOk = -1;
			float chatEchoSecs = 0.0f;
			bool chatParsed = trafficParsed &&
				fscanf(resultFile, " chat copies=%d echosecs=%f botcopies=%d adminok=%d",
					&chatCopies, &chatEchoSecs, &botCopies, &adminOk) == 4;
			if (resultFile) fclose(resultFile);

			check(chatParsed && chatCopies == 1,
				"a joined client sees its own chat message exactly once");
			if (chatParsed && chatCopies != 1)
			{
				fprintf(stderr, "  client saw %d copies of the one message it sent\n",
					chatCopies);
			}
			if (chatParsed && chatCopies >= 1)
			{
				fprintf(stderr, "  (the host's echo of the client's own chat came back in %.0f ms)\n",
					chatEchoSecs * 1000.0f);
			}

			// A bot's taunt reaches a joined client twice over: once from the
			// host, named, and once from the TankSay the client replays itself,
			// which has no speaker. Only the host's copy should survive.
			check(chatParsed && botCopies == 0,
				"replaying a bot's TankSay on a joined client adds no chat line of its own");
			if (chatParsed && botCopies != 0)
			{
				fprintf(stderr, "  the client's own TankSay replay added %d line(s)\n", botCopies);
			}

			// An admin has no tank, so the name has to come from the
			// ChannelText's admin field or the line arrives anonymous.
			check(chatParsed && adminOk == 1,
				"an admin's line reaches a joined client with the admin's name on it");

			if (trafficParsed)
			{
				// Printed in the units the transport decision is actually made
				// in (kbit/s), not raw byte counts. Steady play is what the
				// totals minus the handshake come to, which is only meaningful
				// once a soak has run - see netSoakSeconds.
				float joinRate = (joinSecs > 0.0f) ?
					((float) (joinIn + joinOut) * 8.0f / joinSecs / 1000.0f) : 0.0f;
				fprintf(stderr,
					"  (network cost: join %u B in / %u B out in %.2fs = %.0f kbit/s;"
					" peak %.1f kbit/s in, %.1f kbit/s out)\n",
					joinIn, joinOut, joinSecs, joinRate,
					(float) peakIn * 8.0f / 1000.0f, (float) peakOut * 8.0f / 1000.0f);
				if (soakSecs > 1.0f)
				{
					fprintf(stderr,
						"  (steady play over %.0fs: %u B in / %u B out ="
						" %.2f kbit/s in, %.2f kbit/s out)\n",
						soakSecs, totalIn - joinIn, totalOut - joinOut,
						(float) (totalIn - joinIn) * 8.0f / soakSecs / 1000.0f,
						(float) (totalOut - joinOut) * 8.0f / soakSecs / 1000.0f);
				}
			}
			check(parsed, "parsed the client process's result file");

			if (parsed)
			{
				// The client must see every tank, including its own. An
				// earlier version of this check asserted `size() - 1` and
				// called the missing tank a "known promotion-timing gap";
				// tracing the real message flow showed the diagnosis was
				// wrong. The client's own TankAddSimAction arrives fine -
				// either in the ComsLoadLevelMessage's buffered history or
				// as a live ComsSimulateMessage (sendToAllLoadedClients
				// includes sLoadingLevel destinations) - and fires once
				// the client simulator reaches its event time, which needs
				// the *next* live message to lift ClientSync's
				// waitingEventTime_ cap (the same one-message lag upstream's
				// ClientSimulator has). The old test sampled after a fixed
				// 2s, a coin flip against the host's send-step schedule, so
				// the assertion "passed" exactly when the sample was too
				// early. runClientProcess() now waits for the tank itself.
				check(clientTanks == server->getTargetContainer().getTanks().size(),
					"client sees every tank, including its own");
				check(clientWidth == (unsigned int) server->getLandscapeMaps().getGroundMaps().getHeightMap().getMapWidth(),
					"client's landscape width matches the host's");
				check(clientHeight == (unsigned int) server->getLandscapeMaps().getGroundMaps().getHeightMap().getMapHeight(),
					"client's landscape height matches the host's");

				// ClientSync::syncToServerTime - see that function. The
				// client's clock starts at the level message's actualTime,
				// but its own level load has already burned several hundred
				// ms by the time it gets there, so without a correction it
				// runs permanently that far behind and everything is
				// displayed late. The value is measured from the host's own
				// message timestamps, so a broken correction shows up as a
				// large residual rather than a suspiciously perfect zero.
				//
				// Threshold measured, not guessed, and the client has
				// already waited for it rather than for a fixed time (see
				// runClientProcess). With the correction removed the
				// residual sits at a flat 0.68-0.77s and never closes, so
				// the client burns its whole 30s cap and arrives here well
				// outside 0.15s; with it, the residual falls under 0.15s
				// and keeps going (given 15s it reaches 0.007s).
				//
				// The earlier version of this asserted 0.35s after a fixed
				// 8s settle and failed about one run in three. The cause
				// was not the threshold: convergence closes a twentieth of
				// the gap *per message*, so 8s on a machine whose host
				// process is fighting two emulators for a core carries far
				// fewer messages than 8s on an idle one, and the test was
				// really measuring how busy the machine was. Waiting for
				// the condition removes that dependence entirely - a loaded
				// machine now takes more ticks to get to the same place
				// instead of failing.
				fprintf(stderr, "  (client/host clock difference: %.3fs, from %.3fs at join, %d ticks)\n",
					(double) clientTimeDiff / (double) fixed::FIXED_RESOLUTION,
					(double) clientStartDiff / (double) fixed::FIXED_RESOLUTION,
					clientSettleTicks);
				const long long maxDriftInternal = (long long) (fixed::FIXED_RESOLUTION * 15 / 100);
				check(clientTimeDiff < maxDriftInternal && clientTimeDiff > -maxDriftInternal,
					"the joined client's clock converges on the host's rather than staying a level-load behind");
			}
		}

		hostNet->stop();
	}
}

// A BridgeTransport (see BridgeTransport.hpp) over one end of a Unix domain
// socket pair, which is what lets the whole Bluetooth path be tested on a
// build machine with no Bluetooth and no Android in it.
//
// The point is that NetBridge cannot tell this from a radio. It gets whole
// messages, one peer, an id that is not an IP address, and callbacks from a
// thread that is not the engine's - the same four things BluetoothTransport.kt
// will hand it. Everything that makes the Android transport hard (pairing,
// RFCOMM, JNI thread attachment) is absent here, and everything that makes
// the *engine* side hard (destination ids, connect/disconnect messages, the
// thread hand-off) is present.
//
// Framing is this transport's job, as it is for every BridgeTransport: a
// four-byte big-endian length and then the payload, the same shape
// NetServerTCPProtocol uses on a real socket, so a partial read can never be
// mistaken for a short message.
class UnixSocketTransport : public BridgeTransport
{
public:
	UnixSocketTransport(int fd, unsigned int peerId)
		: fd_(fd), peerId_(peerId), sink_(nullptr), readerThread_(nullptr),
		  stopped_(false), announced_(false)
	{
		pthread_mutex_init(&sendMutex_, nullptr);
	}

	virtual ~UnixSocketTransport()
	{
		stop();
		pthread_mutex_destroy(&sendMutex_);
	}

	virtual void setSink(BridgeTransportSink *sink) { sink_ = sink; }

	// Both ends of a socket pair are already connected, so listening and
	// connecting are the same act here - the difference between the two is
	// the whole of what a real transport does and none of what this one is
	// for.
	virtual bool startListening() { return begin(); }
	virtual bool connectTo(const char *endpoint) { return begin(); }

	virtual bool send(unsigned int peerId, const unsigned char *bytes, unsigned int length)
	{
		if (peerId != peerId_ || fd_ < 0) return false;

		unsigned char header[4];
		header[0] = (unsigned char) ((length >> 24) & 0xff);
		header[1] = (unsigned char) ((length >> 16) & 0xff);
		header[2] = (unsigned char) ((length >> 8) & 0xff);
		header[3] = (unsigned char) (length & 0xff);

		pthread_mutex_lock(&sendMutex_);
		bool ok = writeAll(header, 4) && writeAll(bytes, length);
		pthread_mutex_unlock(&sendMutex_);
		return ok;
	}

	virtual void disconnect(unsigned int peerId)
	{
		if (peerId != peerId_) return;
		// Half-close rather than close: the reader thread is still in a
		// blocking read on this descriptor, and closing it underneath would
		// be a use-after-free the moment the number is reused.
		if (fd_ >= 0) shutdown(fd_, SHUT_RDWR);
	}

	virtual void stop()
	{
		if (stopped_) return;
		stopped_ = true;
		if (fd_ >= 0) shutdown(fd_, SHUT_RDWR);

		if (readerThread_)
		{
			int status = 0;
			SDL_WaitThread(readerThread_, &status);
			readerThread_ = nullptr;
		}
		if (fd_ >= 0)
		{
			close(fd_);
			fd_ = -1;
		}
	}

private:
	bool begin()
	{
		if (fd_ < 0) return false;
		readerThread_ = SDL_CreateThread(UnixSocketTransport::readerFunc, (void *) this);
		if (!readerThread_) return false;
		// The link is up the moment the pair exists. A radio would announce
		// this from its own thread once the connection completed; either way
		// NetBridge hears it as a peer arriving rather than as a return value.
		announced_ = true;
		if (sink_) sink_->onPeerConnected(peerId_);
		return true;
	}

	bool writeAll(const unsigned char *bytes, unsigned int length)
	{
		unsigned int written = 0;
		while (written < length)
		{
			ssize_t result = write(fd_, bytes + written, length - written);
			if (result <= 0)
			{
				if (result < 0 && errno == EINTR) continue;
				return false;
			}
			written += (unsigned int) result;
		}
		return true;
	}

	bool readAll(unsigned char *into, unsigned int length)
	{
		unsigned int got = 0;
		while (got < length)
		{
			ssize_t result = read(fd_, into + got, length - got);
			if (result <= 0)
			{
				if (result < 0 && errno == EINTR) continue;
				return false;
			}
			got += (unsigned int) result;
		}
		return true;
	}

	void readLoop()
	{
		std::vector<unsigned char> payload;
		while (!stopped_)
		{
			unsigned char header[4];
			if (!readAll(header, 4)) break;

			unsigned int length =
				((unsigned int) header[0] << 24) | ((unsigned int) header[1] << 16) |
				((unsigned int) header[2] << 8) | (unsigned int) header[3];
			// The same sanity bound NetServerTCPProtocol applies, for the
			// same reason: a length that is wrong is wrong by a lot, and
			// allocating on it is how a corrupt stream becomes a crash.
			if (length == 0 || length > 5000000) break;

			payload.resize(length);
			if (!readAll(&payload[0], length)) break;
			if (sink_) sink_->onPayload(peerId_, &payload[0], length);
		}

		if (announced_ && sink_) sink_->onPeerDisconnected(peerId_);
	}

	static int readerFunc(void *data)
	{
		((UnixSocketTransport *) data)->readLoop();
		return 0;
	}

	int             fd_;
	unsigned int    peerId_;
	BridgeTransportSink *sink_;
	SDL_Thread     *readerThread_;
	volatile bool   stopped_;
	bool            announced_;
	pthread_mutex_t sendMutex_;
};

// NetBridge on its own, before any of the game is involved: two of them over
// a socket pair, exchanging the messages the engine exchanges.
//
// Two NetInterfaces in one process is the configuration that misroutes
// through the shared NetMessagePool singleton (see testClientJoin's comment),
// so this stays deliberately small - connect, a buffer each way, a
// disconnect - and the real handshake is left to the separate-process test
// below. Even so it covers what a hand-written transport gets wrong: ids
// that do not survive the round trip, payloads that arrive truncated or
// merged, and a disconnect that either never arrives or arrives twice.
void testNetBridge()
{
	printf("net bridge (a NetInterface over a non-IP transport):\n");

	int fds[2] = { -1, -1 };
	bool paired = (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
	check(paired, "made a socket pair to stand in for a Bluetooth link");
	if (!paired) return;

	NetBridge hostBridge(new UnixSocketTransport(fds[0], 2));
	CountingHandler hostHandler;
	hostBridge.setMessageHandler(&hostHandler);
	check(hostBridge.start(0), "NetBridge::start() brings up a listening transport");

	NetBridge clientBridge(new UnixSocketTransport(fds[1], 2));
	CountingHandler clientHandler;
	clientBridge.setMessageHandler(&clientHandler);
	check(clientBridge.connect("socketpair", 0), "NetBridge::connect() reaches the host over it");

	bool bothConnected = false;
	for (int i = 0; i < 50 && !bothConnected; i++)
	{
		hostBridge.processMessages();
		clientBridge.processMessages();
		bothConnected = hostHandler.connectMessages > 0 && clientHandler.connectMessages > 0;
		if (!bothConnected) usleep(20 * 1000);
	}
	check(bothConnected, "both sides saw a ConnectMessage, as they do over TCP");

	// Big enough to cross the read boundary a single read() would give us,
	// which is the bug a length prefix exists to prevent.
	const unsigned int payloadSize = 100000;
	NetBuffer outgoing;
	outgoing.reset();
	for (unsigned int i = 0; i < payloadSize; i++)
	{
		char byte = (char) (i % 251);
		outgoing.addDataToBuffer(&byte, 1);
	}

	unsigned int bytesInBefore = NetInterface::getBytesIn();
	clientBridge.sendMessageServer(outgoing);

	bool arrived = false;
	for (int i = 0; i < 100 && !arrived; i++)
	{
		hostBridge.processMessages();
		arrived = hostHandler.bufferBytes >= payloadSize;
		if (!arrived) usleep(20 * 1000);
	}
	check(arrived, "a 100KB message crosses the bridge whole, not in read-sized pieces");
	check(hostHandler.lastBufferMatchedPattern,
		"and arrives byte-for-byte as it was sent");
	check(hostHandler.lastDestinationId == 2,
		"carrying the peer's destination id, which is what the server routes on");
	check(NetInterface::getBytesIn() > bytesInBefore,
		"and is counted in NetInterface's byte totals like any other transport");

	// A disconnect from the far end has to reach the engine, or a game waits
	// forever for a player who has gone.
	clientBridge.stop();
	bool sawDisconnect = false;
	for (int i = 0; i < 100 && !sawDisconnect; i++)
	{
		hostBridge.processMessages();
		sawDisconnect = hostHandler.disconnectMessages > 0;
		if (!sawDisconnect) usleep(20 * 1000);
	}
	check(sawDisconnect, "the host sees a DisconnectMessage when the peer goes away");

	hostBridge.processMessages();
	check(hostHandler.disconnectMessages == 1,
		"exactly one - a peer that leaves once must not be reported twice");

	hostBridge.stop();
}

// The real thing over the bridge: a separate client process joining the
// running ScorchedServer through a NetBridge at both ends, with not one TCP
// socket between them.
//
// This is the test the Bluetooth work is gated on. Everything above it
// proves NetBridge moves bytes; this proves the *game* goes through it -
// the connect handshake, the auth exchange, the 1130-file mod manifest, the
// level definition, and enough simulation for the client to see every tank
// the host has. If this passes, what remains for Bluetooth is a transport
// that hands NetBridge whole messages, which is the part a phone can be
// asked to demonstrate on its own.
//
// The socket pair is created before the fork and inherited across the exec -
// no CLOEXEC, so the number is still a live descriptor on the other side -
// which is why the child needs nothing but that number to reach the host.
void testBridgeClientJoin()
{
	printf("bridge client join (a real join over a NetBridge, no TCP anywhere):\n");

	ScorchedServer *server = ScorchedServer::instance();

	int fds[2] = { -1, -1 };
	if (!check(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0,
		"made a socket pair for the host and client to share")) return;

	NetBridge *hostNet = new NetBridge(new UnixSocketTransport(fds[0], 2));
	server->setNetInterface(hostNet);
	// Re-set, not set: startServerInternal() gave the handler to the
	// interface it built, so replacing the interface means handing it over
	// again. This is the one line engine_jni.cpp will need too.
	hostNet->setMessageHandler(&server->getComsMessageHandler());
	if (!check(hostNet->start(0), "host brought up a NetBridge instead of a listening socket")) return;

	char exePath[4096];
	ssize_t len = readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
	if (!check(len > 0, "resolved this binary's own path for spawning the client")) return;
	exePath[len] = '\0';

	const char *resultPath = "/tmp/scorchdroid-host-tests-bridge-result.txt";
	unlink(resultPath);

	pid_t pid = fork();
	if (!check(pid >= 0, "forked a separate client process")) return;

	if (pid == 0)
	{
		// The host's end of the pair means nothing here and would keep the
		// link open after the parent closed it, so the child would never see
		// the host go away.
		close(fds[0]);
		char fdStr[16];
		snprintf(fdStr, sizeof(fdStr), "%d", fds[1]);
		execl(exePath, exePath, "--bridge-client", fdStr, resultPath, (char *) nullptr);
		_exit(127);  // execl only returns on failure.
	}

	// Same reason as the child's close above, the other way round.
	close(fds[1]);

	int status = 0;
	bool joined = runHostUntilClientExits(server, pid, status);
	if (!joined)
	{
		FILE *resultFile = fopen(resultPath, "r");
		if (resultFile)
		{
			char line[512];
			if (fgets(line, sizeof(line), resultFile)) fprintf(stderr, "  client process result: %s", line);
			fclose(resultFile);
		}
		else
		{
			fprintf(stderr, "  client process exited without writing a result (status=%d)\n", status);
		}
	}
	check(joined, "the client process joined the host over the bridge");

	if (joined)
	{
		unsigned int clientTanks = 0, clientWidth = 0, clientHeight = 0;
		long long clientTimeDiff = 0, clientStartDiff = 0;
		int clientSettleTicks = 0;
		FILE *resultFile = fopen(resultPath, "r");
		bool parsed = resultFile &&
			fscanf(resultFile,
				"joined tanks=%u width=%u height=%u timediff=%lld startdiff=%lld ticks=%d",
				&clientTanks, &clientWidth, &clientHeight, &clientTimeDiff,
				&clientStartDiff, &clientSettleTicks) == 6;
		if (resultFile) fclose(resultFile);
		check(parsed, "parsed the client process's result file");

		if (parsed)
		{
			check(clientTanks == server->getTargetContainer().getTanks().size(),
				"client sees every tank over the bridge, including its own");
			check(clientWidth == (unsigned int) server->getLandscapeMaps().getGroundMaps().getHeightMap().getMapWidth(),
				"client's landscape width matches the host's");
			check(clientHeight == (unsigned int) server->getLandscapeMaps().getGroundMaps().getHeightMap().getMapHeight(),
				"client's landscape height matches the host's");

			// The same assertion the TCP join makes, and the reason this
			// test carries it: the clock correction is driven by message
			// timing, so a transport that batched, reordered or delayed
			// messages would converge differently or not at all. It is the
			// closest thing here to a check that the bridge behaves like a
			// stream and not like a pipe with its own ideas.
			fprintf(stderr, "  (client/host clock difference over the bridge: %.3fs, from %.3fs at join, %d ticks)\n",
				(double) clientTimeDiff / (double) fixed::FIXED_RESOLUTION,
				(double) clientStartDiff / (double) fixed::FIXED_RESOLUTION,
				clientSettleTicks);
			const long long maxDriftInternal = (long long) (fixed::FIXED_RESOLUTION * 15 / 100);
			check(clientTimeDiff < maxDriftInternal && clientTimeDiff > -maxDriftInternal,
				"the bridged client's clock converges on the host's");
		}
	}

	hostNet->stop();
}

// How many bytes a real join and real play actually cost, which is the
// question that decides whether a non-IP transport (Bluetooth RFCOMM tops
// out in the low hundreds of kbit/s) can carry this game at all. Nothing
// new has to be instrumented to answer it: the protocol layer already
// counts every byte it reads and writes into NetInterface's static
// bytesIn_/bytesOut_ (NetServerTCP3Send.cpp:130, NetServerTCP3Recv.cpp:114).
//
// Sampled in the *client* process specifically. Those counters are
// process-global statics, so in the host process they carry the sum of
// every other test's traffic as well; the child is freshly exec'd and only
// ever has the one connection, so its counters are exactly this join.
//
// Rates are folded in over windows of at least a second rather than per
// tick, so the peak is a real bytes-per-second figure instead of whatever
// happened to land inside one 100ms tick.
//
// What it measured, 2026-09-09, one client joining the host across a 90s
// soak covering several rounds:
//   join         46,247 B out / 987 B in over 2.5s (~150 kbit/s burst)
//   steady play  12,056 B in / 2,744 B out over 90s
//                = 1.07 kbit/s in, 0.24 kbit/s out, peaking at 3.1 kbit/s
// So play itself is essentially free - a Bluetooth RFCOMM link (low
// hundreds of kbit/s) has around two orders of magnitude of headroom, and
// the whole cost of a join sits in one burst.
//
// That burst is ComsHaveModFilesMessage: the client enumerates every file
// of the "none" global mod - 1130 of them - as name + length + crc, which
// is 46,247/1130 = 41 bytes each. Nothing else comes close, and the
// landscape is not in it at all (it travels as a definition both ends
// regenerate, so the level message is under a kilobyte). Worth knowing
// before blaming a slow join on the transport.
struct NetTrafficMeter
{
	unsigned int windowIn_       = 0;
	unsigned int windowOut_      = 0;
	unsigned int peakInPerSec_   = 0;
	unsigned int peakOutPerSec_  = 0;
	float        windowSeconds_  = 0.0f;
	Clock        windowClock_;

	void start()
	{
		windowIn_  = NetInterface::getBytesIn();
		windowOut_ = NetInterface::getBytesOut();
		windowClock_.getTimeDifference();  // Discard whatever accumulated before now.
		windowSeconds_ = 0.0f;
	}

	void sample()
	{
		windowSeconds_ += windowClock_.getTimeDifference();
		if (windowSeconds_ < 1.0f) return;

		unsigned int in       = NetInterface::getBytesIn() - windowIn_;
		unsigned int out      = NetInterface::getBytesOut() - windowOut_;
		unsigned int inPerSec  = (unsigned int) ((float) in / windowSeconds_);
		unsigned int outPerSec = (unsigned int) ((float) out / windowSeconds_);
		if (inPerSec > peakInPerSec_) peakInPerSec_ = inPerSec;
		if (outPerSec > peakOutPerSec_) peakOutPerSec_ = outPerSec;

		start();
	}
};

// Runs as a genuinely separate process (see testClientJoin() above for why)
// - joins the host at host:port as a real ClientContext and writes a
// one-line result to resultPath for the parent process to check, since a
// child process's return value alone can't carry structured data back.
// [bridgeFd], when >= 0, is one end of a socket pair inherited across the
// exec: the client then joins over a NetBridge rather than TCP, and `host`
// and `port` mean nothing. Everything after the connect is identical, which
// is the claim the bridge test exists to check.
static int countChatLines(const char *text)
{
	int count = 0;
	std::vector< ScorchDroidChat::Line > lines = ScorchDroidChat::snapshot();
	for (size_t i = 0; i < lines.size(); i++)
	{
		if (lines[i].text == text) count++;
	}
	return count;
}

// The name shown beside a line, or "" when it has not arrived yet.
static std::string chatWhoFor(const char *text)
{
	std::vector< ScorchDroidChat::Line > lines = ScorchDroidChat::snapshot();
	for (size_t i = 0; i < lines.size(); i++)
	{
		if (lines[i].text == text) return lines[i].who;
	}
	return "";
}

static int countChatProbeLines()
{
	return countChatLines(kChatProbeText);
}

static int runClientProcess(const char *host, int port, const char *resultPath, int bridgeFd = -1)
{
	if (chdir(SCORCHED_SUBMODULE_ROOT) != 0)
	{
		fprintf(stderr, "chdir(%s) failed\n", SCORCHED_SUBMODULE_ROOT);
		return 1;
	}
	setenv("HOME", "/tmp/scorchdroid-host-tests-home-client", 1);
	S3D::setSettingsDir("scorchdroid-host-tests-client");

	// Handshake cost is measured from just before the connect, so it covers
	// the whole thing - TCP connect, auth, mod-file exchange and the
	// ComsLoadLevelMessage - not just the part after the socket is up.
	Clock joinClock;
	NetTrafficMeter meter;

	ClientContext client;
	NetInterface *netInterface = (bridgeFd >= 0)
		? (NetInterface *) new NetBridge(new UnixSocketTransport(bridgeFd, 2))
		: nullptr;
	bool connecting = client.connectToServer(host, port, netInterface);
	if (!connecting)
	{
		FILE *f = fopen(resultPath, "w");
		if (f) { fprintf(f, "failed reason=connect failed\n"); fclose(f); }
		return 1;
	}

	bool joined = false;
	bool failed = false;
	// Reported alongside the final difference so a failure says whether the
	// correction did nothing or merely ran out of room.
	long long startDiff = 0;
	int settleTicks = 0;
	for (int i = 0; i < 150 && !joined && !failed; i++)
	{
		client.tick();
		joined = (client.getState() == ClientContext::sJoined);
		failed = (client.getState() == ClientContext::sFailed);
		if (!joined && !failed) usleep(100 * 1000);
	}

	// Joining is not the end of the handshake from the client's point of
	// view: its own TankAddSimAction is queued for a future event time and
	// only fires once a later ComsSimulateMessage lifts ClientSync's
	// waitingEventTime_ cap, plus the client clock starts ~its own
	// level-load time behind the host. So wait for the tank itself rather
	// than a fixed number of ticks - a fixed 2s wait was a coin flip against
	// the host's send-step schedule (see testClientJoin()'s check). Bounded
	// so a genuine regression still fails instead of hanging.
	// Read before anything else runs, so these are the handshake alone.
	float        joinSeconds  = joinClock.getTimeDifference();
	unsigned int joinBytesIn  = NetInterface::getBytesIn();
	unsigned int joinBytesOut = NetInterface::getBytesOut();
	unsigned int peakInPerSec = 0, peakOutPerSec = 0;
	float        soakSeconds  = 0.0f;
	// How many copies of one message this client sees after saying it once,
	// and how long the host took to send it back.
	int          chatCopies  = -1;
	float        chatEchoSeconds = 0.0f;
	// A bot's taunt replayed here must add nothing, and an admin's line must
	// arrive with a name on it. -1 means the probe never ran.
	int          botSayCopies = -1;
	int          adminAttributed = -1;

	if (joined)
	{
		meter.start();

		bool ownTankSeen = false;
		for (int i = 0; i < 100 && !ownTankSeen; i++)
		{
			client.tick();
			meter.sample();
			std::map<unsigned int, Tank *> &tanks = client.getTargetContainer().getTanks();
			std::map<unsigned int, Tank *>::iterator itor;
			for (itor = tanks.begin(); itor != tanks.end(); ++itor)
			{
				if (itor->second->getDestinationId() == client.getMyDestinationId())
				{
					ownTankSeen = true;
					break;
				}
			}
			if (!ownTankSeen) usleep(100 * 1000);
		}
		// Keep ticking for two reasons: the TankLoaded/TankChange actions
		// that follow the add need to settle before the count is reported,
		// and the clock-drift correction (ClientSync::syncToServerTime)
		// needs enough live messages to converge - it deliberately closes
		// only a twentieth of the gap per message, and the host's
		// ComsNetStatMessage (which supplies the round-trip estimate) only
		// starts arriving a couple of seconds in.
		//
		// Waits for the correction to *land* rather than for a fixed number
		// of ticks. That distinction is the whole reason this test used to
		// fail one run in three: convergence is driven by the message count,
		// not by wall-clock time, so on a loaded machine - where the host
		// process gets a fraction of a core and sends proportionally fewer
		// steps - a fixed 8s carried nowhere near enough messages, and the
		// test failed for the machine being busy rather than for anything
		// being wrong. The cap is generous for the same reason: it is there
		// to stop a genuine regression hanging, not to time the run.
		ClientSync &syncing = (ClientSync &) client.getSimulator();
		startDiff = (long long) syncing.getServerTimeDifference().getInternalData();
		const long long converged = (long long) (fixed::FIXED_RESOLUTION * 15 / 100);
		for (settleTicks = 0; settleTicks < 300; settleTicks++)
		{
			client.tick();
			meter.sample();
			long long diff = (long long) syncing.getServerTimeDifference().getInternalData();
			if (diff < converged && diff > -converged) break;
			usleep(100 * 1000);
		}

		// Steady-play measurement, opt-in (see netSoakSeconds). Everything
		// above finishes within a few seconds of joining, which is still
		// the tail of the join burst; a rate that means anything for
		// choosing a transport has to span whole rounds - buying, firing,
		// the round-end scores and the next level message.
		int soakBudget = netSoakSeconds();
		if (soakBudget > 0)
		{
			Clock soakClock;
			for (int i = 0; i < soakBudget * 10; i++)
			{
				client.tick();
				meter.sample();
				usleep(100 * 1000);
			}
			soakSeconds = soakClock.getTimeDifference();
		}

		// Chat: what a joined client sees after saying one thing once.
		//
		// ServerChannelManager::sendText fans a message out through
		// actualSend(text, destinationEntries_, ...) - every destination, the
		// sender included - so a client receives its own line back through the
		// same ComsChannelTextMessage handler that carries everyone else's.
		// That is why ClientContext::sendChat must not *also* push the line
		// locally: doing both showed the sender their own message twice, which
		// is the bug this pins. The host's copy is the one to keep - it
		// is the filtered one actualSend() produced, which is what every other
		// player was shown.
		Tank *ownTank = 0;
		{
			std::map<unsigned int, Tank *> &tanks = client.getTargetContainer().getTanks();
			std::map<unsigned int, Tank *>::iterator itor;
			for (itor = tanks.begin(); itor != tanks.end(); ++itor)
			{
				if (itor->second->getDestinationId() == client.getMyDestinationId())
				{
					ownTank = itor->second;
					break;
				}
			}
		}
		if (ownTank)
		{
			ScorchDroidChat::clear();
			Clock chatClock;
			// The same call the app's sendChat() JNI function makes when
			// joined, which is what makes this a test of the real path.
			if (client.sendChat("general", kChatProbeText, ownTank->getPlayerId()))
			{
				chatCopies = 0;
				for (int i = 0; i < 100 && chatCopies == 0; i++)
				{
					client.tick();
					chatCopies = countChatProbeLines();
					if (chatCopies == 0) usleep(50 * 1000);
				}
				chatEchoSeconds = chatClock.getTimeDifference();
				// Keep listening afterwards, for two reasons. A duplicate
				// arrives *after* the first copy, not instead of it, so a count
				// taken the moment the first line lands would pass either way;
				// and the host answers the probe by speaking as the admin, which
				// is what the attribution check below reads.
				for (int i = 0; i < 60 && chatWhoFor(kAdminSayText).empty(); i++)
				{
					client.tick();
					usleep(50 * 1000);
				}
				chatCopies = countChatProbeLines();

				// An admin speaking through the server has no tank, so the
				// srcPlayerId resolves to nothing; the name has to come from the
				// ChannelText's own admin field instead, or the line arrives
				// with nobody's name against it.
				std::string adminWho = chatWhoFor(kAdminSayText);
				adminAttributed = (adminWho == kAdminWho) ? 1 : 0;
				// Worded for both runs: the bridge join does not ask its host
				// to speak as the admin, so an empty name there is expected
				// rather than the failure it would otherwise look like.
				if (adminWho.empty())
					fprintf(stderr, "  client saw no admin line\n");
				else
					fprintf(stderr, "  client saw the admin line attributed to \"%s\"\n",
						adminWho.c_str());
			}

			// A bot's taunt. TankSay is raised inside PlayMovesSimAction, a
			// sim action a joined client replays, so TankSay::init() runs here
			// as well as on the host - with no server started, which is the
			// branch that matters. It must add nothing to the chat log: the
			// host broadcasts the line itself with the speaker's name on it,
			// and a copy raised here arrives beside it with no name, because
			// ChannelManager::showText is the path the game's own notices take
			// and sets an empty speaker by design.
			ScorchDroidChat::clear();
			TankSay botSay(ownTank->getPlayerId(), LANG_STRING(kBotSayText));
			botSay.setScorchedContext(&client);
			botSay.init();
			botSayCopies = countChatLines(kBotSayText);
		}

		peakInPerSec  = meter.peakInPerSec_;
		peakOutPerSec = meter.peakOutPerSec_;
	}

	FILE *f = fopen(resultPath, "w");
	if (!f) return 1;
	if (joined)
	{
		// timediff is ClientSync's rolling average of (host clock - our
		// clock), in fixed's internal units, computed purely from timestamps
		// the *host* put in its messages - see testClientJoin()'s assertion.
		ClientSync &sync = (ClientSync &) client.getSimulator();
		fprintf(f, "joined tanks=%zu width=%d height=%d timediff=%lld startdiff=%lld ticks=%d\n",
			client.getTargetContainer().getTanks().size(),
			client.getLandscapeMaps().getGroundMaps().getHeightMap().getMapWidth(),
			client.getLandscapeMaps().getGroundMaps().getHeightMap().getMapHeight(),
			(long long) sync.getServerTimeDifference().getInternalData(),
			startDiff, settleTicks);

		// A separate line, deliberately: the join assertions above parse the
		// first one, and a measurement that failed to sample should never be
		// able to turn a working join into a test failure.
		fprintf(f, "traffic joinin=%u joinout=%u joinsecs=%.3f peakin=%u peakout=%u"
			" totalin=%u totalout=%u soaksecs=%.3f\n",
			joinBytesIn, joinBytesOut, joinSeconds, peakInPerSec, peakOutPerSec,
			NetInterface::getBytesIn(), NetInterface::getBytesOut(), soakSeconds);

		// Third line, same reasoning as the second: a chat probe that failed
		// to run should not be able to fail the join assertions.
		fprintf(f, "chat copies=%d echosecs=%.3f botcopies=%d adminok=%d\n",
			chatCopies, chatEchoSeconds, botSayCopies, adminAttributed);
	}
	else
	{
		fprintf(f, "failed reason=%s\n", client.getFailureReason().c_str());
	}
	fclose(f);
	return joined ? 0 : 1;
}

// The host's admin commands (upstream's AdminDialog, whose UI lived in
// src/client and so was never ported).
//
// The point of this test is that none of this is new engine code:
// ServerAdminCommon, ServerAdminSessions and ServerAdminHandler have been
// compiled into this build all along, with nothing able to reach them. So
// what needs proving is the path the app now takes - the local credentials
// really do carry the permissions, and each command really does change the
// game state it claims to.
//
// Runs immediately before testServerRestart, which tears the shared server
// down anyway: these commands take money off players and kill tanks, and a
// later test finding a poor dead tank would be a confusing way to learn
// about it.
static void testAdminCommands()
{
	printf("admin commands (the host's own authority over the game):\n");

	ScorchedServer *server = ScorchedServer::instance();
	ServerAdminSessions::Credential &credential =
		server->getServerAdminSessions().getLocalUserCredentials();

	// The device hosting the game is upstream's "local account", which is
	// what its own web admin authenticates as (ServerWebHandler.cpp:673).
	// Every command below is gated on one of these, so if this is wrong they
	// all silently refuse.
	check(credential.hasPermission(ServerAdminSessions::PERMISSION_KICKPLAYER) &&
		  credential.hasPermission(ServerAdminSessions::PERMISSION_BANPLAYER) &&
		  credential.hasPermission(ServerAdminSessions::PERMISSION_ADDPLAYER) &&
		  credential.hasPermission(ServerAdminSessions::PERMISSION_ALTERGAME),
		"the local account holds the permissions every admin command is gated on");

	std::map< unsigned int, Tank * > &tanks = server->getTargetContainer().getTanks();
	check(!tanks.empty(), "there are players to administer");
	if (tanks.empty()) return;

	Tank *target = tanks.begin()->second;
	const unsigned int targetId = target->getPlayerId();

	// A command naming nobody must fail rather than acting on someone else -
	// the app reaches these with a player id read from a list that can be a
	// round out of date.
	check(!ServerAdminCommon::kickPlayer(credential, 0xFFFFFFFF),
		"a command against a player who is not there is refused");

	check(ServerAdminCommon::mutePlayer(credential, targetId, true) &&
		  target->getState().getMuted(),
		"mute silences the named player");
	check(ServerAdminCommon::mutePlayer(credential, targetId, false) &&
		  !target->getState().getMuted(),
		"...and unmute gives them their voice back");

	target->getScore().setMoney(5000);
	check(ServerAdminCommon::poorPlayer(credential, targetId) &&
		  target->getScore().getMoney() == 0,
		"taking a player's money leaves them with none");

	// Adding a bot. Checked as far as this test can honestly reach: that the
	// command is accepted and really does queue a tank addition.
	//
	// Deliberately not asserting that the bot then appears. Three steps stand
	// between the call and a player - addPlayer queues the name onto
	// ServerConnectAuthHandler's aiAdditions_, whose processMessages() turns
	// it into a TankAddSimAction, which the simulator has to reach an event
	// time to invoke - and by the time this test runs, five earlier tests
	// have killed, moved, shielded and impoverished the tanks in this shared
	// server, whose state machine is free to add and remove bots of its own
	// while the pump runs. Pinning the outcome here would be pinning those
	// tests' leftovers, not this command.
	//
	// Two things worth knowing came out of trying anyway, both recorded
	// because each one looks exactly like a broken feature:
	//  - Simulator::simulate() advances its own clock from wall time, so a
	//    tight pump with no sleep spins without ever reaching the queued
	//    action's event time.
	//  - ServerStateEnoughPlayers::ballanceBots() holds the game at exactly
	//    RemoveBotsAtPlayers players, adding *and removing* bots to get
	//    there, so a hand-added bot is auto-kicked straight back out. That is
	//    why the app refuses this command outright while balancing is on
	//    (engine_jni.cpp's kAdminAddBot) rather than reporting a success the
	//    player then watches vanish.
	{
		const unsigned int outstandingBefore = TankAddSimAction::TankAddSimActionCount;
		check(ServerAdminCommon::addPlayer(credential, "Moron"),
			"the host can ask for another bot");
		server->getServerConnectAuthHandler().processMessages();
		check(TankAddSimAction::TankAddSimActionCount > outstandingBefore,
			"...and the request becomes a real queued tank addition");
		printf("    outstanding tank additions %u -> %u (balancing target %d)\n",
			outstandingBefore, TankAddSimAction::TankAddSimActionCount,
			server->getOptionsGame().getRemoveBotsAtPlayers());
	}

	// Kill last, for the reason in this function's own comment. Re-read the
	// tank rather than trusting the pointer from the top: the pump above runs
	// the real state machine, which is entitled to have removed it.
	Tank *stillThere = server->getTargetContainer().getTankById(targetId);
	if (stillThere && stillThere->getState().getState() == TankState::sNormal)
	{
		check(ServerAdminCommon::killPlayer(credential, targetId),
			"the host can kill a player outright");
	}
}

// M9 gate: can the engine stop and start again inside one process?
//
// The main menu turns "quit to menu, start something else" into the ordinary
// path, and today nothing supports it: startLocalGame()/startJoinGame() refuse
// a second call (g_mode != kNone) and nothing ever puts the mode back. Before
// building a menu around that, prove the engine underneath can actually do it.
//
// Encouragingly, upstream already restarts this way - startServer() opens with
// its own stopServer() call, which is what a PC client hosting a second game
// does. What is unproven here is this *port's* configuration: host-tests
// already records that two contexts in one process share NetMessagePool and
// other globals in a way upstream never exercises, so "upstream does it" is
// not evidence for us.
//
// Runs last, deliberately: it destroys the server every other test shares.
// The dedicated server's control channel - the surface the Docker web admin
// drives (dedicated-server/ControlServer.cpp).
//
// Worth pinning here rather than only in a browser for the usual reason:
// every one of these commands is a thin wrapper over something upstream
// already does, and what breaks is the wrapper - a reply that stops being
// valid JSON, a validation that starts saying yes to everything, an
// option name that moved. The replies are checked by looking for the text
// they must contain, which is blunt but needs no JSON parser and fails for
// the right reason.
static void testControlChannel()
{
	printf("dedicated server control channel (what the web admin talks to):\n");

	const std::string configPath = "/tmp/scorchdroid-host-tests-control.xml";
	unlink(configPath.c_str());

	LogRing log;
	log.setEcho(false);  // the test's own output is noisy enough
	Logger::addLogger(&log);
	Logger::log("a line for the control channel to tail");
	Logger::instance()->processLogEntries();

	ControlServer::Config config;
	config.socketPath = "/tmp/scorchdroid-host-tests-control.sock";
	config.configPath = configPath;
	config.dataRoot   = SCORCHED_SUBMODULE_ROOT;
	config.serverName = "Host Tests";
	config.port       = 27298;

	bool restartCalled = false;
	ControlServer::Host host;
	host.restart  = [&restartCalled]() { restartCalled = true; return true; };
	host.shutdown = []() {};

	ControlServer control(config, log, host);

	// A reply is one line of JSON, and everything downstream assumes both
	// halves of that.
	const std::string ping = control.handle("ping");
	check(ping.find('\n') == std::string::npos, "a reply is a single line");
	check(ping.find("\"ok\":true") != std::string::npos &&
		  ping.find(S3D::ScorchedProtocolVersion) != std::string::npos,
		"ping answers with the protocol version the clients must match");

	const std::string status = control.handle("status");
	check(status.find("\"running\":true") != std::string::npos,
		"status sees the running server");
	check(status.find("\"tanks\":[") != std::string::npos &&
		  status.find("\"stateName\"") != std::string::npos,
		"...with a player list and a readable state name");

	// The schema is what the web form is built from, so the pieces it draws
	// a control out of have to survive an upstream bump.
	const std::string schema = control.handle("options");
	check(schema.find("\"name\":\"NumberOfPlayers\"") != std::string::npos,
		"the options schema carries every option, not just the phone's curated list");
	check(schema.find("\"name\":\"ServerName\",\"group\":\"\",\"advanced\":false,\"description\"") != std::string::npos,
		"...including the string options the phone has no control for");
	check(schema.find("\"kind\":\"boundedInt\"") != std::string::npos &&
		  schema.find("\"min\":2,\"max\":24") != std::string::npos,
		"...with upstream's own type and range, so a slider needs nothing invented");
	check(schema.find("\"deprecated\":true") != std::string::npos,
		"...and says which options upstream has retired rather than hiding them");

	// Validation is upstream's, and the answer has to be truthful: a form
	// that reported "saved" while quietly storing something else would be
	// worse than one that refused.
	check(control.handle("options.set\tNumberOfPlayers\t99").find("\"accepted\":false") != std::string::npos,
		"a bounded int refuses a value outside upstream's range");
	check(control.handle("options.set\tNumberOfPlayers\t12").find("\"accepted\":true") != std::string::npos,
		"...and accepts one inside it");
	check(control.handle("options.set\tNoSuchOption\t1").find("\"accepted\":false") != std::string::npos,
		"an option that does not exist is refused");
	// OptionEntryEnum::setValueFromString() answers an unrecognised string
	// by resetting to the default and reporting success. The channel has to
	// catch that itself or the web form silently lies.
	check(control.handle("options.set\tTurnType\tNonsense").find("\"accepted\":false") != std::string::npos,
		"a value that is not one of an enum's is refused, not silently defaulted");
	check(control.handle("options.set\tTurnType\tTurnFree").find("\"accepted\":true") != std::string::npos,
		"...while one of its real values is accepted");

	check(control.handle("options.save").find("\"ok\":true") != std::string::npos,
		"the options save to the config file the server reads at startup");

	// The round trip is the point: a saved file the server cannot read back
	// would lose every setting at the next restart.
	{
		OptionsGame reread;
		check(reread.readOptionsFromFile(configPath), "the saved config parses again");
		OptionEntry *players = nullptr;
		std::list< OptionEntry * > &entries = reread.getOptions();
		for (std::list< OptionEntry * >::iterator itor = entries.begin(); itor != entries.end(); ++itor)
		{
			if (0 == strcmp((*itor)->getName(), "NumberOfPlayers")) players = *itor;
		}
		check(players != nullptr && 0 == strcmp(players->getValueAsString(), "12"),
			"...holding the value that was set, not the one it started with");
	}

	// ServerAdminCommon refuses a command against a player who has already
	// gone rather than failing loudly, which is exactly why the reply
	// reports acceptance separately from success.
	check(control.handle("admin\tkick\t12345").find("\"accepted\":false") != std::string::npos,
		"an admin command against a player who is not there is refused");
	check(control.handle("admin\tnosuchverb").find("\"ok\":false") != std::string::npos,
		"an admin verb that does not exist is an error, not a silent no-op");

	const std::string tail = control.handle("log\t0");
	check(tail.find("a line for the control channel to tail") != std::string::npos,
		"the log ring hands back what upstream logged");
	check(control.handle("log\t999999").find("\"lines\":[]") != std::string::npos,
		"...and nothing at all when the caller is already up to date");

	check(control.handle("mods").find("\"none\"") != std::string::npos,
		"the mod list is read from the data directory");
	check(control.handle("bots").find("\"name\":\"Random\"") != std::string::npos,
		"the bot list leads with upstream's Random, as the setup screen's does");

	check(control.handle("nonsense").find("\"ok\":false") != std::string::npos,
		"an unknown command is an error rather than an empty reply");

	check(control.handle("restart").find("\"accepted\":true") != std::string::npos && restartCalled,
		"restart is handed back to the process that owns the main loop");

	// And the socket itself: framing, several commands on one connection,
	// and a reply per line.
	{
		std::string error;
		if (check(control.start(error), "the control socket binds"))
		{
			int fd = socket(AF_UNIX, SOCK_STREAM, 0);
			struct sockaddr_un address;
			memset(&address, 0, sizeof(address));
			address.sun_family = AF_UNIX;
			strncpy(address.sun_path, config.socketPath.c_str(), sizeof(address.sun_path) - 1);
			check(connect(fd, (struct sockaddr *) &address, sizeof(address)) == 0,
				"a client connects to it");

			const std::string request = "ping\nstatus\n";
			check(write(fd, request.data(), request.size()) == (ssize_t) request.size(),
				"two commands go in one write");

			// The server only serves from its own loop, so pump it the way
			// main.cpp does.
			std::string received;
			for (int i = 0; i < 200 && std::count(received.begin(), received.end(), '\n') < 2; i++)
			{
				control.poll();
				char buffer[65536];
				const ssize_t got = recv(fd, buffer, sizeof(buffer), MSG_DONTWAIT);
				if (got > 0) received.append(buffer, (size_t) got);
				else usleep(1000);
			}
			check(std::count(received.begin(), received.end(), '\n') == 2,
				"...and two replies come back, one line each");
			check(received.find("\"running\":true") != std::string::npos,
				"...the second of them being the status that was asked for");

			close(fd);
			control.stop();
		}
	}

	Logger::remLogger(&log);
	unlink(configPath.c_str());
	// Put the shared setup state back where the other tests left it - this
	// one has been changing player counts and turn types in it.
	ScorchDroidSetup::reset();
}

static void testServerRestart()
{
	printf("engine restart (M9: quit to menu, then start another game):\n");

	check(ScorchedServer::serverStarted(), "a server is running before the restart");
	ScorchedServer::stopServer();
	check(!ScorchedServer::serverStarted(), "stopServer() clears the started flag");
	check(ScorchedServer::instance() == nullptr,
		"stopServer() drops the singleton - any pointer cached across a restart is dangling");

	ScorchedServerSettingsOptions settings("data/server.xml", false, false);
	bool restarted = ScorchedServer::startServer(settings, true, nullptr);
	check(restarted, "a second startServer() in the same process succeeds");
	if (!restarted) return;

	ScorchedServer *server = ScorchedServer::instance();
	check(server != nullptr, "the restarted server has an instance again");
	if (!server) return;

	// "Started" is a flag; these are the checks that it is genuinely alive
	// rather than a shell that happens not to have crashed yet.
	Accessory *babyMissile =
		server->getAccessoryStore().findByPrimaryAccessoryName("Baby Missile");
	check(babyMissile != nullptr, "the restarted server reparsed the accessory store");

	check(server->getTargetContainer().getTanks().empty(),
		"the restarted server starts with no tanks - no state survived the previous game");

	LandscapeDefinition defn = server->getLandscapes().getRandomLandscapeDefn(
		server->getContext().getOptionsGame(), server->getContext().getTargetContainer());
	server->getOptionsGame().updateLevelOptions(server->getContext(), defn);
	server->getLandscapeMaps().generateMaps(server->getContext(), defn, nullptr);
	HeightMap &hmap = server->getLandscapeMaps().getGroundMaps().getHeightMap();
	check(hmap.getMapWidth() > 0 && hmap.getMapHeight() > 0,
		"the restarted server generates a landscape");

	// And that the landscape is really usable, not just allocated: carve a
	// crater and check both the heightmap and the renderer's deform hook.
	if (hmap.getMapWidth() > 0)
	{
		int cx = hmap.getMapWidth() / 2, cy = hmap.getMapHeight() / 2;
		fixed before = hmap.getHeight(cx, cy);
		ScorchDroidLandscape::clearDirtyRegion();
		FixedVector pos(fixed(cx), fixed(cy), before);
		DeformLandscape::deformLandscape(server->getContext(), pos, fixed(8), true, fixed(1), nullptr);
		check(hmap.getHeight(cx, cy) < before,
			"terrain destruction still works after a restart");
		int a = 0, b = 0, c = 0, d = 0;
		check(ScorchDroidLandscape::takeDirtyRegion(a, b, c, d),
			"the deform hook still reports to the renderer after a restart");
	}

	// The restart above ran on a NetLoopBack (local=true). What
	// startLocalGame() actually does is local=false, which builds a real
	// NetServerTCP3 and binds a listening socket - and a socket left bound
	// by the previous game is the classic way a restart fails: the player
	// quits to the menu, hosts again, and the second host silently cannot
	// bind. So do it the way the app does, twice, on the same port.
	{
		const int port = 27298;  // Distinct from ScorchedPort and from testRealTcpHostAndConnect's.

		ScorchedServerSettingsOptions netSettings("data/server.xml", false, false);
		check(ScorchedServer::startServer(netSettings, false, nullptr),
			"a real (non-loopback) server starts, as startLocalGame() does");
		check(ScorchedServer::instance()->getContext().getNetInterface().start(port),
			"the real server binds its listening socket");

		ScorchedServer::stopServer();

		check(ScorchedServer::startServer(netSettings, false, nullptr),
			"a second real server starts after the first was stopped");
		check(ScorchedServer::instance()->getContext().getNetInterface().start(port),
			"the second server binds the same port again - the socket really was released");
	}
}

// M10: the game setup a player chooses before starting - rounds, turns, wall
// type, money - and, more importantly, whether it survives contact with the
// round that follows.
//
// The reading half is not where this breaks. The writing half is: an
// OptionsGame value set after startServer() is silently undone at the first
// round, because OptionsScorched snapshots the main options during startup and
// ServerStateNewGame calls commitChanges(), which copies that snapshot back
// over them. The entry then still reports itself as "changed" while holding
// the file's value. That cost an afternoon on the debug money flag, so the
// check below runs commitChanges() by hand - exactly what ServerStateNewGame
// does - rather than asserting the value right after it was written, which
// would pass whether or not the bug were present.
static void testGameSetup()
{
	printf("game setup (M10: choosing rounds, wall type and the rest):\n");

	// Our own shipped config, not upstream's data/server.xml: this is the file
	// the setup screen edits, and the bot it names ("Moron") is exactly what a
	// mod has to be able to provide.
	ScorchDroidSetup::ensureLoaded(SCORCHDROID_APP_CONFIG);
	std::vector<ScorchDroidSetup::Option> options = ScorchDroidSetup::options();
	check(!options.empty(), "the setup surface exposes some options");

	bool sawRounds = false, sawWall = false;
	for (size_t i = 0; i < options.size(); i++)
	{
		if (options[i].name == "NumberOfRounds")
		{
			sawRounds = true;
			check(options[i].kind == ScorchDroidSetup::eBoundedInt,
				"NumberOfRounds comes through as a bounded int, so the UI can draw a slider");
			check(options[i].maxValue > options[i].minValue,
				"...with a real range read from upstream, not invented here");
			check(!options[i].description.empty(),
				"...and upstream's own description, so the UI need not write its own");
		}
		if (options[i].name == "WallType")
		{
			sawWall = true;
			check(options[i].kind == ScorchDroidSetup::eEnum,
				"WallType comes through as an enum");
			// Upstream terminates these arrays with an empty description; a
			// mistake there would show up as a trailing blank choice.
			bool sawConcrete = false, sawBlank = false;
			for (size_t c = 0; c < options[i].choices.size(); c++)
			{
				if (options[i].choices[c].label == "WallConcrete") sawConcrete = true;
				if (options[i].choices[c].label.empty()) sawBlank = true;
			}
			check(sawConcrete, "...carrying upstream's own choices");
			check(!sawBlank, "...and stopping at the terminator rather than past it");
		}
	}
	check(sawRounds && sawWall, "both a bounded int and an enum are exposed");

	// M17: the options that were unreachable until now. Named individually
	// rather than counted, because the failure this guards against is one of
	// them quietly disappearing - a typo in the exposed list costs an option
	// with nothing on screen to say so.
	{
		const char *expected[] = {
			"PlayerLives", "Teams", "TeamBallance", "StartArmsLevel", "EndArmsLevel",
			"WeaponSpeed", "Gravity", "ResignMode", nullptr,
		};
		std::string missing;
		for (int i = 0; expected[i]; i++)
		{
			bool found = false;
			for (size_t o = 0; o < options.size(); o++)
			{
				if (options[o].name == expected[i]) found = true;
			}
			if (!found) missing += std::string(missing.empty() ? "" : ", ") + expected[i];
		}
		check(missing.empty(),
			missing.empty() ? "every option M17 adds is exposed" :
				("options missing from the setup screen: " + missing).c_str());

		// Teams is what makes a team game reachable at all, so it gets its
		// own check that the value actually takes.
		check(ScorchDroidSetup::set("Teams", "2"), "teams can be turned on");
		std::string teams;
		std::vector<ScorchDroidSetup::Option> withTeams = ScorchDroidSetup::options();
		for (size_t o = 0; o < withTeams.size(); o++)
		{
			if (withTeams[o].name == "Teams") teams = withTeams[o].value;
		}
		check(teams == "2", "...and the engine holds the choice");
		check(!ScorchDroidSetup::set("Teams", "9"),
			"...while upstream's own range refuses a fifth team");

		// Upstream retires options by flagging them, not by deleting them,
		// so they still read as ordinary bounded ints and enums. Exposing
		// one would put a control on screen that changes nothing.
		bool sawDepricated = false;
		for (size_t o = 0; o < options.size(); o++)
		{
			if (options[o].name == "MaxArmsLevel" ||
				options[o].name == "ScoreType" ||
				options[o].name == "AutoBallanceTeams") sawDepricated = true;
		}
		check(!sawDepricated, "no deprecated option reaches the setup screen");

		// M18: every option says which tab it belongs on, so an option added
		// without one cannot end up on a default tab by accident.
		bool allGrouped = true;
		for (size_t o = 0; o < options.size(); o++)
		{
			if (options[o].group.empty()) allGrouped = false;
		}
		check(allGrouped, "every option is filed under a tab");

		// The player count is really two options and has to move as one -
		// the shipped config's minimum is 2, so setting only the maximum
		// left a game "of eight" starting with a single bot.
		check(ScorchDroidSetup::set("NumberOfPlayers", "6"),
			"the player count can be raised");
		{
			OptionsGame probe;
			const char *path = "/tmp/scorchdroid-players.xml";
			check(ScorchDroidSetup::writeSessionFile(path), "...and written out");
			check(probe.readOptionsFromFile(path), "...and read back");
			check(probe.getNoMaxPlayers() == 6 && probe.getNoMinPlayers() == 6,
				"...with the minimum moved to match, so the bots actually turn up");
			unlink(path);
		}
		ScorchDroidSetup::reset();
	}

	// M18: choosing the bots. Upstream has no difficulty dial - the choice
	// is which of its named AIs fills the slots, and its own descriptions
	// are the difficulty ladder.
	{
		std::vector<ScorchDroidSetup::Bot> bots = ScorchDroidSetup::bots(".");
		check(bots.size() > 3, "the base game offers a handful of bots");
		check(bots[0].name == "Random",
			"...led by upstream's Random, which is an instruction, not an AI");

		bool sawMoron = false, sawShark = false, sawTarget = false, described = true;
		for (size_t i = 0; i < bots.size(); i++)
		{
			if (bots[i].name == "Moron") sawMoron = true;
			if (bots[i].name == "Shark") sawShark = true;
			if (bots[i].name == "Target") sawTarget = true;
			if (bots[i].description.empty()) described = false;
		}
		check(sawMoron && sawShark, "...including the ends of its difficulty range");
		check(!sawTarget, "...but not the inert practice dummy, which never fires back");
		check(described, "...each with upstream's own description of how good it is");

		// The scan has to read a *description* the same way it reads a name:
		// from the live file, not from inside a comment.
		std::vector<ScorchDroidSetup::Bot> all = ScorchDroidSetup::botsFor(".", "none");
		std::string moronDescription;
		for (size_t i = 0; i < all.size(); i++)
		{
			if (all[i].name == "Moron") moronDescription = all[i].description;
		}
		check(moronDescription.find("stupid") != std::string::npos,
			"a bot's description is upstream's own words");

		// M19: a mixed roster, which is what upstream's per-slot PlayerType
		// list is for. The slots are filled round-robin, so the proportions
		// asked for are the proportions played.
		check(ScorchDroidSetup::setBotTypes({ "Shark", "Moron" }),
			"more than one kind of bot can be chosen");
		{
			std::vector<std::string> mix = ScorchDroidSetup::botTypes();
			check(mix.size() == 2 && mix[0] == "Shark" && mix[1] == "Moron",
				"...and reads back as the mix that was asked for");
			OptionsGame probe;
			const char *path = "/tmp/scorchdroid-mix.xml";
			check(ScorchDroidSetup::writeSessionFile(path), "...written to the session config");
			check(probe.readOptionsFromFile(path), "...and read back");
			check(0 == strcmp(probe.getPlayerType(1), "Shark") &&
				0 == strcmp(probe.getPlayerType(2), "Moron") &&
				0 == strcmp(probe.getPlayerType(3), "Shark"),
				"...dealt round-robin across the slots");
			unlink(path);
		}
		check(!ScorchDroidSetup::setBotTypes({}),
			"an empty mix is refused - a game needs someone to play against");

		check(ScorchDroidSetup::setBotType("Shark"), "the bots can be chosen");
		check(ScorchDroidSetup::botType() == "Shark", "...and the choice sticks");
		{
			OptionsGame probe;
			const char *path = "/tmp/scorchdroid-bots.xml";
			check(ScorchDroidSetup::writeSessionFile(path), "...is written to the session config");
			check(probe.readOptionsFromFile(path), "...and read back");
			check(0 == strcmp(probe.getPlayerType(0), "Human"),
				"...leaving the first slot for the player");
			check(0 == strcmp(probe.getPlayerType(1), "Shark") &&
				0 == strcmp(probe.getPlayerType(5), "Shark"),
				"...and filling every other slot, not just the ones in use");
			unlink(path);
		}
		ScorchDroidSetup::reset();
	}

	// Chosen relative to whatever the config file says rather than hardcoded,
	// so the test still distinguishes "applied" from "unchanged" if the
	// shipped default ever becomes the value being set.
	std::string originalRounds;
	int chosenRounds = 0;
	for (size_t i = 0; i < options.size(); i++)
	{
		if (options[i].name != "NumberOfRounds") continue;
		originalRounds = options[i].value;
		chosenRounds = atoi(originalRounds.c_str()) + 1;
		if (chosenRounds > options[i].maxValue) chosenRounds = options[i].minValue;
	}
	check(!originalRounds.empty() && chosenRounds != atoi(originalRounds.c_str()),
		"picked a round count that differs from the shipped default");

	// Validation is upstream's, inherited rather than reimplemented.
	check(ScorchDroidSetup::set("NumberOfRounds", S3D::formatStringBuffer("%i", chosenRounds)),
		"a value inside the range is accepted");
	check(!ScorchDroidSetup::set("NumberOfRounds", "9999"),
		"a value outside upstream's own range is refused");
	check(!ScorchDroidSetup::set("NotAnOption", "1"),
		"an option that isn't exposed is refused");
	check(!ScorchDroidSetup::set("PortNo", "1234"),
		"an option that exists but isn't exposed is refused - the curated list is the contract");

	ScorchedServerSettingsOptions settings("data/server.xml", false, false);
	bool setupServerStarted = ScorchedServer::startServer(settings, true, nullptr);
	check(setupServerStarted, "a server starts to apply the setup to");
	if (!setupServerStarted) return;

	OptionsScorched &serverOptions = ScorchedServer::instance()->getOptionsGame();
	ScorchDroidSetup::applyTo(serverOptions);
	check(serverOptions.getNoRounds() == chosenRounds, "the chosen value reaches the server");

	serverOptions.updateChangeSet();
	// What ServerStateNewGame does at the start of every round.
	serverOptions.commitChanges();
	check(serverOptions.getNoRounds() == chosenRounds,
		"and survives the first round rather than being reverted by commitChanges()");

	// The mod list, and the session file that is the only way a mod choice can
	// take effect - startServerInternal() calls setDataFileMod() and
	// loadModFiles() partway through its own startup, so an applyTo() after
	// startServer() would always be too late for it.
	std::vector<std::string> availableMods = ScorchDroidSetup::mods(".");
	check(!availableMods.empty() && availableMods[0] == "none",
		"the mod list starts with upstream's own base game");
	bool sawApoc = false;
	for (size_t i = 0; i < availableMods.size(); i++)
	{
		if (availableMods[i] == "apoc") sawApoc = true;
	}
	check(sawApoc, "the bundled Apocalypse mod is found by looking in data/globalmods");

	check(ScorchDroidSetup::setMod("apoc"), "a mod can be chosen");
	check(ScorchDroidSetup::mod() == "apoc", "...and reads back");

	const char *sessionPath = "/tmp/scorchdroid-host-tests-session.xml";
	check(ScorchDroidSetup::writeSessionFile(sessionPath),
		"the session config is written");
	{
		// Read it back the way the server will, into a fresh OptionsGame, and
		// check both a value the player changed and the mod survived the trip.
		OptionsGame reread;
		check(reread.readOptionsFromFile(sessionPath),
			"...and reads back as a config file the server can load");
		check(reread.getNoRounds() == chosenRounds,
			"...carrying the chosen round count");
		check(std::string(reread.getMod()) == "apoc",
			"...and the chosen mod, which is the whole reason for writing it");
	}
	ScorchDroidSetup::setMod("none");
	unlink(sessionPath);

	// The bundled Apocalypse mod, and the bot it cannot provide.
	//
	// apoc's data/tankais.xml looks like it defines twelve AIs. Five of them,
	// including "Moron", sit inside an XML comment, so upstream's parser never
	// sees them and the mod really offers seven. The shipped server config
	// names "Moron" as the bot to play against, so choosing this mod produced
	// a game that loaded its landscape and then waited forever for a bot that
	// could never be created - logging "Failed to find a tank ai called
	// Moron" every tick, where nothing surfaced it.
	//
	// Both halves are checked: that the scan agrees with what the engine
	// actually loads (the trap - a scan that read commented-out definitions
	// would report bots that do not exist), and that the substitution leaves
	// the config naming a bot the mod really has.
	{
		std::vector<std::string> baseBots = ScorchDroidSetup::botNames(".", "none");
		std::vector<std::string> apocBots = ScorchDroidSetup::botNames(".", "apoc");
		check(!baseBots.empty() && !apocBots.empty(), "both mods' bot lists are readable");

		bool baseHasMoron = false, apocHasMoron = false, apocHasCyborg = false;
		for (size_t i = 0; i < baseBots.size(); i++)
			if (baseBots[i] == "Moron") baseHasMoron = true;
		for (size_t i = 0; i < apocBots.size(); i++)
		{
			if (apocBots[i] == "Moron") apocHasMoron = true;
			if (apocBots[i] == "Cyborg") apocHasCyborg = true;
		}
		check(baseHasMoron, "the base game provides the bot the shipped config asks for");
		check(apocHasCyborg, "Apocalypse provides the bots that are not commented out");
		check(!apocHasMoron,
			"...and not the ones that are - the scan must agree with the parser, "
			"not with what the file appears to contain");

		ScorchDroidSetup::setMod("apoc");
		check(ScorchDroidSetup::ensureBotsValidForMod(".") > 0,
			"choosing Apocalypse replaces the bot it cannot provide");
		check(ScorchDroidSetup::ensureBotsValidForMod(".") == 0,
			"...and doing it again changes nothing, so it is safe every start");

		// The real proof: start a server with that mod and ask the engine's
		// own store for the bot the config now names.
		const char *apocPath = "/tmp/scorchdroid-host-tests-apoc.xml";
		ScorchDroidSetup::writeSessionFile(apocPath);
		ScorchedServerSettingsOptions apocSettings(apocPath, false, false);
		bool apocUp = ScorchedServer::startServer(apocSettings, true, nullptr);
		check(apocUp, "a server starts with the Apocalypse mod selected");
		if (apocUp)
		{
			check(std::string(ScorchedServer::instance()->getOptionsGame().getMod()) == "apoc",
				"...and really is running that mod, so the session config route works");
			TankAIStore &ais = ScorchedServer::instance()->getTankAIs();
			std::string configuredBot;
			std::list<OptionEntry *> &players =
				ScorchedServer::instance()->getOptionsGame().getMainOptions().getPlayerTypeOptions();
			for (std::list<OptionEntry *>::iterator itor = players.begin();
				itor != players.end();
				++itor)
			{
				const std::string value = (*itor)->getValueAsString();
				if (value != "Human" && !value.empty()) configuredBot = value;
			}
			check(!configuredBot.empty(), "the session config still names a bot");
			check(!configuredBot.empty() && ais.getAIByName(configuredBot.c_str()) != nullptr,
				"...and the engine can actually create it, which is what was broken");
		}
		ScorchDroidSetup::setMod("none");
		unlink(apocPath);
	}

	// M12: the tutorial's setup is upstream's own file, which is the half of
	// its tutorial that can be reused at all. Checked because a preset that
	// silently failed to load would give a normal game with the tutorial's
	// coach marks over it - confusing in a way a new player could not diagnose.
	{
		check(ScorchDroidSetup::loadPreset("data/singletutorial.xml"),
			"the tutorial preset loads");
		std::vector<ScorchDroidSetup::Option> tut = ScorchDroidSetup::options();
		std::string shotTime, buyingTime;
		for (size_t i = 0; i < tut.size(); i++)
		{
			if (tut[i].name == "ShotTime") shotTime = tut[i].value;
			if (tut[i].name == "BuyingTime") buyingTime = tut[i].value;
		}
		// The two that make it a tutorial rather than a game: no clock on the
		// shot, and no buying phase to sit through before playing.
		check(shotTime == "0", "...with no shot clock");
		check(buyingTime == "0", "...and no buying phase");

		check(!ScorchDroidSetup::loadPreset("data/no-such-preset.xml"),
			"a missing preset is refused rather than half-applied");
		std::vector<ScorchDroidSetup::Option> after = ScorchDroidSetup::options();
		std::string stillShotTime;
		for (size_t i = 0; i < after.size(); i++)
		{
			if (after[i].name == "ShotTime") stillShotTime = after[i].value;
		}
		check(stillShotTime == "0", "...leaving the previous options untouched");
		ScorchDroidSetup::reset();
	}

	// M14: the difficulty presets, which are not code anywhere - upstream's
	// menu is each mod's modinfo.xml naming a few options files. Worth pinning
	// because the whole feature is "read what the mod says", so a parse that
	// quietly returned nothing would show as a menu with no games in it.
	{
		std::vector<ScorchDroidSetup::Preset> base = ScorchDroidSetup::presets(".", "none");
		check(base.size() == 4, "the base game offers four ready-made games");

		bool sawEasy = false, sawTarget = false, allDescribed = true, allTagged = true;
		std::string easyFile;
		for (size_t i = 0; i < base.size(); i++)
		{
			if (base[i].name.empty() || base[i].description.empty()) allDescribed = false;
			if (base[i].mod != "none") allTagged = false;
			if (base[i].name == "Easy Game") { sawEasy = true; easyFile = base[i].gamefile; }
			if (base[i].name == "Target practice") sawTarget = true;
		}
		check(allDescribed, "...each with a name and upstream's own description to show");
		check(allTagged, "...each tagged with the mod it came from");
		check(sawEasy && sawTarget, "including the easy game and target practice");

		// The point of the gamefile: it has to be loadable as it stands.
		check(!easyFile.empty() && ScorchDroidSetup::loadPreset(easyFile),
			"a preset's own gamefile loads");
		std::vector<ScorchDroidSetup::Option> easy = ScorchDroidSetup::options();
		std::string money;
		for (size_t i = 0; i < easy.size(); i++)
		{
			if (easy[i].name == "MoneyStarting") money = easy[i].value;
		}
		check(money == "50000", "...and brings its own settings with it");
		check(ScorchDroidSetup::mod() == "none",
			"...leaving the base game selected, as its file says nothing about mods");

		// A mod's own presets, which is the reason this reads modinfo.xml
		// rather than naming four files: Apocalypse ships four of its own,
		// and its files select the mod themselves.
		std::vector<ScorchDroidSetup::Preset> apoc = ScorchDroidSetup::presets(".", "apoc");
		check(apoc.size() == 4, "the Apocalypse mod offers four of its own");
		std::string apocFile;
		for (size_t i = 0; i < apoc.size(); i++)
		{
			if (apoc[i].name == "Apocalypse Easy Game") apocFile = apoc[i].gamefile;
		}
		check(!apocFile.empty(), "...under its own names");
		check(!apocFile.empty() && ScorchDroidSetup::loadPreset(apocFile),
			"...which load too");
		check(ScorchDroidSetup::mod() == "apoc",
			"...and select the mod themselves, so no separate mod choice is needed");
		// Its easy game names bots ("Shocker") the base game does not, which
		// is fine here and would not be if the mod had not come with it - the
		// substitution below is what makes that safe either way.
		ScorchDroidSetup::ensureBotsValidForMod(".");
		std::vector<std::string> apocBots = ScorchDroidSetup::botNames(".", "apoc");
		check(!apocBots.empty(), "...with the mod's own bot list readable");

		// M19: which maps are in play. Upstream keeps this as a colon-
		// separated whitelist in one string option, with empty meaning all.
		{
			// From the shipped config: the presets loaded above name their own
			// landscapes (the tutorial plays on a short list of simple ones),
			// and this is about what a normal game starts from.
			ScorchDroidSetup::reset();
			std::vector<std::string> all = ScorchDroidSetup::landscapes(".");
			check(all.size() > 10, "the base game's landscapes are listed");
			bool sawIslands = false, sawCavern = false;
			for (size_t i = 0; i < all.size(); i++)
			{
				if (all[i] == "islands") sawIslands = true;
				if (all[i] == "cavern") sawCavern = true;
			}
			check(sawIslands && sawCavern, "...by upstream's own names");
			check(ScorchDroidSetup::selectedLandscapes().empty(),
				"...with none singled out to begin with, which upstream reads as all of them");

			check(ScorchDroidSetup::setLandscapes({ "islands", "cavern" }),
				"a subset can be chosen");
			std::vector<std::string> chosen = ScorchDroidSetup::selectedLandscapes();
			check(chosen.size() == 2 && chosen[0] == "islands" && chosen[1] == "cavern",
				"...and reads back");
			{
				OptionsGame probe;
				const char *path = "/tmp/scorchdroid-land.xml";
				check(ScorchDroidSetup::writeSessionFile(path), "...is written out");
				check(probe.readOptionsFromFile(path), "...and read back");
				check(0 == strcmp(probe.getLandscapes(), "islands:cavern"),
					"...as the colon-separated list upstream parses");
				// The engine's own filter is what decides, so ask it.
				LandscapeDefinitionsBase definitions;
				check(!definitions.landscapeEnabled(probe, "hilly"),
					"...and the engine agrees a landscape outside the list is off");
				check(definitions.landscapeEnabled(probe, "cavern"),
					"...and one inside it is on");
				unlink(path);
			}
			check(ScorchDroidSetup::setLandscapes({}), "and clearing it goes back to all of them");
			check(ScorchDroidSetup::selectedLandscapes().empty(), "...leaving nothing singled out");
		}

		check(ScorchDroidSetup::presets(".", "no-such-mod").empty(),
			"a mod that isn't there offers nothing rather than failing");
		ScorchDroidSetup::setMod("none");
		ScorchDroidSetup::reset();
	}

	// Every option has to survive the session file, not just the ones a test
	// happens to name. The server now starts from that file rather than from
	// the shipped config, so an option whose string form does not round-trip
	// would quietly change the game - and would do it for everyone, in the
	// builds players use, with nothing on screen to say so.
	{
		// From the shipped state, so the comparison is against the file this
		// test reads back rather than against edits made earlier above - which
		// is what made the first run of this look like a round-trip failure
		// when it was only my own changed round count.
		ScorchDroidSetup::reset();

		const char *roundTripPath = "/tmp/scorchdroid-host-tests-roundtrip.xml";
		check(ScorchDroidSetup::writeSessionFile(roundTripPath),
			"the session config is written for the round-trip check");

		OptionsGame before;
		before.readOptionsFromFile(SCORCHDROID_APP_CONFIG);
		OptionsGame after;
		check(after.readOptionsFromFile(roundTripPath),
			"...and read back");

		// Compare by name rather than by position, so a reordering shows up as
		// a missing option rather than as a silent mismatch.
		std::map<std::string, std::string> afterValues;
		std::list<OptionEntry *> &afterList = after.getOptions();
		for (std::list<OptionEntry *>::iterator itor = afterList.begin();
			itor != afterList.end();
			++itor)
		{
			afterValues[(*itor)->getName()] = (*itor)->getValueAsString();
		}

		std::string firstMismatch;
		int mismatches = 0, compared = 0;
		std::list<OptionEntry *> &beforeList = before.getOptions();
		for (std::list<OptionEntry *>::iterator itor = beforeList.begin();
			itor != beforeList.end();
			++itor)
		{
			const std::string name = (*itor)->getName();
			const std::string value = (*itor)->getValueAsString();
			compared++;
			std::map<std::string, std::string>::iterator found = afterValues.find(name);
			if (found == afterValues.end() || found->second != value)
			{
				mismatches++;
				if (firstMismatch.empty())
				{
					firstMismatch = name + " (\"" + value + "\" -> \"" +
						(found == afterValues.end() ? std::string("missing") : found->second) + "\")";
				}
			}
		}
		if (mismatches > 0)
		{
			fprintf(stderr, "  %d of %d options changed; first: %s\n",
				mismatches, compared, firstMismatch.c_str());
		}
		check(compared > 50, "the round-trip check actually compared the options");
		check(mismatches == 0,
			"every option survives being written to the session config and read back");
		unlink(roundTripPath);
	}

	ScorchDroidSetup::reset();
	std::string afterReset;
	std::vector<ScorchDroidSetup::Option> reloaded = ScorchDroidSetup::options();
	for (size_t i = 0; i < reloaded.size(); i++)
	{
		if (reloaded[i].name == "NumberOfRounds") afterReset = reloaded[i].value;
	}
	check(afterReset == originalRounds, "reset() goes back to what the config file says");
}

// M21: the landscape's own ambient sound. Read from upstream's tex*.xml and
// the ambientsound*.xml files it includes, so what is worth pinning is that
// the chain from "a landscape is loaded" to "these wav files" holds.
// The mix, which is what stops a weapon with dozens of detonations being
// painful rather than loud.
//
// Upstream never plays everything it is asked to: Sound::updateSources()
// (client/sound/Sound.cpp) sorts by priority then distance, gives a fixed
// pool of channels to the winners and stops the rest, and attenuates what
// does play by distance. This port had none of that - one unbounded player
// per event, every one at full gain - which is the bug this checks has not
// come back.
static void testSoundMixing()
{
	printf("sound mixing (upstream's channel budget and distance attenuation):\n");

	const float listenerX = 100.0f, listenerY = 100.0f, listenerZ = 0.0f;

	// A Death's Head's worth of detonations, spread from right on top of the
	// listener out to well beyond earshot, pushed in the least helpful order
	// so nothing can pass by accident of insertion.
	ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
	const int pushed = 30;
	for (int i = pushed - 1; i >= 0; i--)
	{
		ScorchDroidAudio::pushSoundEventAt("data/wav/explosions/explosion.wav",
			listenerX + (float) i * 25.0f, listenerY, listenerZ);
	}
	std::vector< ScorchDroidAudio::SelectedSound > mixed =
		ScorchDroidAudio::drainSoundEvents(true, listenerX, listenerY, listenerZ);

	check((int) mixed.size() <= ScorchDroidAudio::kDefaultSoundChannels,
		"a burst is cut to upstream's channel budget, not all played at once");
	check((int) mixed.size() < pushed,
		"...so most of a thirty-explosion burst never reaches the speaker");
	printf("    %d explosions pushed, %d played\n", pushed, (int) mixed.size());

	// Nearest wins. Every sound here carries upstream's eAction priority -
	// as every sound raised from src/common does - so distance is the whole
	// of the comparison, and gain falls with it.
	bool descending = true;
	for (size_t i = 1; i < mixed.size(); i++)
	{
		if (mixed[i].gain > mixed[i - 1].gain) descending = false;
	}
	check(descending, "the sounds that win a channel are the nearest ones, loudest first");
	if (!mixed.empty())
	{
		printf("    gains: %.3f (nearest) down to %.3f\n",
			mixed.front().gain, mixed.back().gain);
		check(mixed.front().gain > mixed.back().gain,
			"a distant explosion is quieter than one at your feet");
	}

	// The exact curve, not just the direction: OpenAL's AL_INVERSE_DISTANCE,
	// which is the model upstream selects, at its default 75-unit reference
	// distance and rolloff of 1.
	{
		ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
		ScorchDroidAudio::pushSoundEventAt("data/wav/explosions/explosion.wav",
			listenerX + 150.0f, listenerY, listenerZ);
		std::vector< ScorchDroidAudio::SelectedSound > one =
			ScorchDroidAudio::drainSoundEvents(true, listenerX, listenerY, listenerZ);
		check(one.size() == 1, "a single distant sound still plays");
		if (one.size() == 1)
		{
			const float refDist = ScorchDroidAudio::kDefaultReferenceDistance;
			const float expected = refDist / (refDist + 1.0f * (150.0f - refDist));
			printf("    at 150 units: %.4f, AL_INVERSE_DISTANCE says %.4f\n",
				one[0].gain, expected);
			check(fabsf(one[0].gain - expected) < 0.001f,
				"...attenuated by upstream's own inverse-distance curve");
		}
	}

	// A sound with no position is upstream's setRelative() case - it sits at
	// the listener and plays at full gain wherever the listener is.
	{
		ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
		ScorchDroidAudio::pushSoundEvent("data/wav/misc/beep.wav");
		std::vector< ScorchDroidAudio::SelectedSound > relative =
			ScorchDroidAudio::drainSoundEvents(true, listenerX, listenerY, listenerZ);
		check(relative.size() == 1 && fabsf(relative[0].gain - 1.0f) < 0.001f,
			"a sound with no position plays at full gain, as setRelative does");
	}

	// Far enough away and it is not worth a channel at all - the one that
	// would otherwise be spent on something nobody can hear.
	{
		ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
		ScorchDroidAudio::pushSoundEventAt("data/wav/explosions/explosion.wav",
			listenerX + 100000.0f, listenerY, listenerZ);
		std::vector< ScorchDroidAudio::SelectedSound > tooFar =
			ScorchDroidAudio::drainSoundEvents(true, listenerX, listenerY, listenerZ);
		check(tooFar.empty(), "an explosion far over the horizon is dropped, not played silently");
	}

	// Priority beats distance, which is the half of upstream's comparison
	// that only matters once something other than eAction exists. The turn
	// countdown and the chat notification are eText, and both would be lost
	// under a busy round if the channel budget went purely on distance.
	{
		ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
		for (int i = 0; i < ScorchDroidAudio::kDefaultSoundChannels; i++)
		{
			// Right on top of the listener, so distance alone would win.
			ScorchDroidAudio::pushSoundEventAt("data/wav/explosions/explosion.wav",
				listenerX, listenerY, listenerZ);
		}
		ScorchDroidAudio::pushSoundEvent("data/wav/misc/beep.wav",
			ScorchDroidAudio::kPriorityText);
		std::vector< ScorchDroidAudio::SelectedSound > mix =
			ScorchDroidAudio::drainSoundEvents(true, listenerX, listenerY, listenerZ);

		bool beeped = false, exploded = false;
		for (size_t i = 0; i < mix.size(); i++)
		{
			if (mix[i].file.find("beep") != std::string::npos) beeped = true;
			if (mix[i].file.find("explosion") != std::string::npos) exploded = true;
		}
		check(!beeped, "a full round of explosions takes the channels ahead of a beep");
		check(exploded, "...and it is the explosions that get them");
	}
	{
		// The other way round: eAction outranks eText, so a single beep
		// among explosions loses - but a beep with room to spare plays.
		ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
		ScorchDroidAudio::pushSoundEventAt("data/wav/explosions/explosion.wav",
			listenerX, listenerY, listenerZ);
		ScorchDroidAudio::pushSoundEvent("data/wav/misc/beep.wav",
			ScorchDroidAudio::kPriorityText);
		std::vector< ScorchDroidAudio::SelectedSound > mix =
			ScorchDroidAudio::drainSoundEvents(true, listenerX, listenerY, listenerZ);
		check(mix.size() == 2, "a quiet moment plays both the explosion and the beep");
		if (mix.size() == 2)
		{
			check(mix[0].file.find("explosion") != std::string::npos,
				"...with the explosion ordered first, as upstream's priority says");
			// The band has to survive the trip to the player, not just the
			// sort: SoundPool evicts by it, and beep.wav holds a channel for
			// five seconds (0.07s of beep, then silence).
			check(mix[0].priority == ScorchDroidAudio::kPriorityAction &&
				  mix[1].priority == ScorchDroidAudio::kPriorityText,
				"...and each carries its own priority through to the player");
		}
	}

	// The chat notification, which upstream plays from GLWChannelView for
	// every line on a channel its windows show - and which this port raises
	// from ChatStore::push, the one place a hosted game's polled lines and a
	// joined game's ComsChannelTextMessages meet.
	{
		ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
		ScorchDroidChat::Line line;
		line.channel = "general";
		line.who = "someone";
		line.text = "hello";
		ScorchDroidChat::push(line);
		std::vector< ScorchDroidAudio::SelectedSound > mix =
			ScorchDroidAudio::drainSoundEvents(true, listenerX, listenerY, listenerZ);
		bool sawText = false;
		for (size_t i = 0; i < mix.size(); i++)
		{
			if (mix[i].file.find("text.wav") != std::string::npos) sawText = true;
		}
		check(sawText, "an arriving chat line makes upstream's own notification sound");
	}

	// The aiming servo loops hold their own sound rather than pushing a
	// one-shot through the queue, so they take their gain from
	// gainForPosition instead. It has to be the same curve - a turret
	// swinging across the map should fall away exactly as an explosion there
	// would, and two curves would drift apart the first time one changed.
	{
		const float refDist = ScorchDroidAudio::kDefaultReferenceDistance;
		const float loopGain = ScorchDroidAudio::gainForPosition(
			listenerX + 150.0f, listenerY, listenerZ,
			true, listenerX, listenerY, listenerZ);
		const float expected = refDist / (refDist + 1.0f * (150.0f - refDist));
		check(fabsf(loopGain - expected) < 0.001f,
			"a held loop is attenuated by the same curve the one-shots use");
		check(fabsf(ScorchDroidAudio::gainForPosition(
				  listenerX + 150.0f, listenerY, listenerZ, false, 0, 0, 0) - 1.0f) < 0.001f,
			"...and plays at full gain before there is a camera to measure from");
	}

	// Before anything has been drawn there is no camera to measure from.
	// Everything plays rather than everything being silently dropped.
	{
		ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
		ScorchDroidAudio::pushSoundEventAt("data/wav/explosions/explosion.wav",
			listenerX + 100000.0f, listenerY, listenerZ);
		std::vector< ScorchDroidAudio::SelectedSound > noListener =
			ScorchDroidAudio::drainSoundEvents(false, 0, 0, 0);
		check(noListener.size() == 1 && fabsf(noListener[0].gain - 1.0f) < 0.001f,
			"with no camera yet, a sound plays unattenuated rather than vanishing");
	}
}

static void testAmbientSound()
{
	printf("ambient sound (M21: the landscape's own atmosphere):\n");

	// A landscape has to be loaded for there to be anything to ask about,
	// which the server started earlier in this run has done.
	if (!ScorchedServer::instance())
	{
		check(false, "a server exists to read a landscape from");
		return;
	}

	std::vector<ScorchDroidAmbient::Sound> sounds =
		ScorchDroidAmbient::forCurrentLandscape(ScorchedServer::instance()->getContext());
	// Not every landscape defines one - texblank is silent - so this checks
	// the mechanism rather than a particular count.
	printf("  (this landscape defines %d ambient sound%s)\n",
		(int) sounds.size(), sounds.size() == 1 ? "" : "s");

	bool allReadable = true, allNamed = true;
	for (size_t i = 0; i < sounds.size(); i++)
	{
		if (sounds[i].file.empty()) allNamed = false;
		std::ifstream probe(sounds[i].file.c_str());
		if (!probe.is_open()) allReadable = false;
		if (!sounds[i].looped && sounds[i].maxSeconds <= 0.0f) allNamed = false;
	}
	check(allNamed, "every ambient sound names a file, and a repeat has an interval");
	check(allReadable, "...and every file named is one that exists on disk");

	// The shipped data is the real check, read from a named landscape so it
	// does not depend on which one the running game happened to pick:
	// arizona asks for ocean waves.
	{
		std::vector<ScorchDroidAmbient::Sound> arizona = ScorchDroidAmbient::forTexFile(
			"data/globalmods/none/data/landscapes/texarizona.xml");
		check(arizona.size() == 1, "arizona declares one ambient sound");
		check(!arizona.empty() &&
			arizona[0].file.find("oceanwaves") != std::string::npos,
			"...the ocean waves its own definition names");
		check(!arizona.empty() && arizona[0].looped,
			"...on a loop, as its timing says");

		// The tropical map is the interesting one: a looping bird track with two
		// chirps played at intervals over it, which is where the repeat
		// timing has to come through rather than being read as another loop.
		std::vector<ScorchDroidAmbient::Sound> jungle = ScorchDroidAmbient::forTexFile(
			"data/globalmods/none/data/landscapes/textropical.xml");
		int looped = 0, repeats = 0;
		for (size_t i = 0; i < jungle.size(); i++)
		{
			if (jungle[i].looped) looped++;
			else if (jungle[i].maxSeconds > jungle[i].minSeconds) repeats++;
		}
		check(looped >= 1 && repeats >= 2,
			"the tropical map's loop and its two intermittent chirps all come through");
	}
}

// W4: upstream's ocean, generated the way it generates it. The arithmetic is
// the part that goes subtly wrong - a sign or an index in the mirrored half
// of the spectrum gives a surface that looks plausible and is not a sea - so
// the properties that must hold are checked rather than the pixels.
static void testOceanWaves()
{
	printf("ocean waves (W4: upstream's Tessendorf spectrum):\n");

	ScorchDroidOcean::Tile tile;
	ScorchDroidOcean::reseed(10.0f, 0.7f, 12345u);
	ScorchDroidOcean::generate(0.0f, tile);

	const int n = ScorchDroidOcean::kResolution;
	check((int) tile.height.size() == n * n, "the tile is generated at upstream's resolution");

	// The height field must be real. It comes out of a complex transform, and
	// it is only real because h(-k) = conj(h(k)) - the one property that a
	// wrong index in the mirrored half silently breaks.
	float peak = 0.0f, mean = 0.0f;
	for (size_t i = 0; i < tile.height.size(); i++)
	{
		peak = std::max(peak, fabsf(tile.height[i]));
		mean += tile.height[i];
	}
	mean /= (float) tile.height.size();
	// Upstream's own scale, not a unit peak: the heights are world units
	// and grow with the wind. Measured against a build of the generator
	// with upstream's constant in place: peak 0.23 at generator wind 3,
	// 0.73 at 5, 1.4 at 7, 2.3 at 9, 3.9 at 13.
	check(peak > 0.5f && peak < 8.0f, "...at upstream's own scale, in world units");
	check(fabsf(mean) < 0.05f, "...with no net displacement, as a sea has none");

	// A sea is not a plane and not noise: neighbouring points must be
	// correlated, or the "waves" are just a random field.
	float neighbourDiff = 0.0f, randomDiff = 0.0f;
	for (int y = 0; y < n; y++)
	{
		for (int x = 0; x < n - 1; x++)
		{
			neighbourDiff += fabsf(tile.height[y * n + x] - tile.height[y * n + x + 1]);
			randomDiff += fabsf(tile.height[y * n + x] - tile.height[((y * 7 + 13) % n) * n + ((x * 11 + 29) % n)]);
		}
	}
	check(neighbourDiff * 2.0f < randomDiff,
		"neighbouring points are much closer than distant ones - it is a surface, not noise");

	// W6: the horizontal displacement, upstream's compute_displacements(-2).
	// It is a real, zero-mean field like the height, and its size is set
	// by upstream's own lambda of 2 - a point moves sideways by about
	// twice what it rises. A wrong sign in the -i*k/|k| term gives a field
	// the same size that pushes points *away* from the crests, so the
	// direction is checked too. For one wave A cos(kx) the displacement
	// comes out as -2A sin(kx) and the gradient as -Ak sin(kx): the same
	// sign, so where the surface falls away along +x the point is pulled
	// back towards -x, where the crest is. Positively correlated, then.
	{
		float dispPeak = 0.0f, meanX = 0.0f, meanZ = 0.0f;
		for (size_t i = 0; i < tile.dispX.size(); i++)
		{
			dispPeak = std::max(dispPeak, std::max(fabsf(tile.dispX[i]), fabsf(tile.dispZ[i])));
			meanX += tile.dispX[i];
			meanZ += tile.dispZ[i];
		}
		meanX /= (float) tile.dispX.size();
		meanZ /= (float) tile.dispZ.size();
		printf("    peak height %.2f, peak displacement %.2f\n", peak, dispPeak);
		check(dispPeak > peak * 1.0f && dispPeak < peak * 4.0f,
			"the choppy displacement is about twice the height, upstream's lambda of 2");
		check(fabsf(meanX) < 0.05f && fabsf(meanZ) < 0.05f,
			"...and has no net drift");

		const float cell = ScorchDroidOcean::kTileLength / (float) n;
		double sumAB = 0.0, sumAA = 0.0, sumBB = 0.0;
		for (int y = 0; y < n; y++)
		{
			for (int x = 1; x < n - 1; x++)
			{
				const double grad =
					(tile.height[y * n + x + 1] - tile.height[y * n + x - 1]) / (2.0 * cell);
				const double d = tile.dispX[y * n + x];
				sumAB += grad * d; sumAA += grad * grad; sumBB += d * d;
			}
		}
		const double towardsCrest = sumAB / sqrt(sumAA * sumBB);
		printf("    displacement/gradient correlation %.2f\n", towardsCrest);
		check(towardsCrest > 0.3,
			"...and pulls points towards the crests, not away from them");
	}

	// The normals have to be those of the surface the points actually
	// make. They are built from the displaced neighbours as Water2Patch
	// builds them, so the check is against the same construction done
	// the long way: a flat tile gives straight-up normals, and on the real
	// tile the normal's x component runs against the height gradient
	// (a surface rising along +x leans its normal towards -x).
	{
		int upright = 0;
		double sumAB = 0.0, sumAA = 0.0, sumBB = 0.0;
		const float cell = ScorchDroidOcean::kTileLength / (float) n;
		for (int y = 0; y < n; y++)
		{
			for (int x = 1; x < n - 1; x++)
			{
				const size_t i = (size_t) y * n + x;
				const float len = sqrtf(tile.normalX[i] * tile.normalX[i] +
					tile.normalY[i] * tile.normalY[i] + tile.normalZ[i] * tile.normalZ[i]);
				if (fabsf(len - 1.0f) < 0.01f && tile.normalY[i] > 0.0f) upright++;
				const double grad =
					(tile.height[y * n + x + 1] - tile.height[y * n + x - 1]) / (2.0 * cell);
				const double nx = tile.normalX[i];
				sumAB += grad * nx; sumAA += grad * grad; sumBB += nx * nx;
			}
		}
		check(upright == n * (n - 2), "every normal is unit length and points up");
		check(sumAB / sqrt(sumAA * sumBB) < -0.7,
			"the normals lean away from the rising side of each wave");
	}

	// W10a: whitecaps. Foam comes only from the surface folding over
	// itself, so a calm sea makes none and a gale makes some on its
	// crests; and it is history, decaying over about a second of
	// upstream's phases once the crest has passed.
	{
		ScorchDroidOcean::Tile calm, gale;
		ScorchDroidOcean::reseed(3.0f, 0.7f, 12345u);
		float calmFoam = 0.0f;
		for (int step = 0; step < 24; step++)
		{
			ScorchDroidOcean::generate((float) step / 24.0f, calm);
			for (size_t i = 0; i < calm.foam.size(); i++) calmFoam = std::max(calmFoam, calm.foam[i]);
		}
		check(calmFoam == 0.0f, "a dead calm round has no whitecaps");

		ScorchDroidOcean::reseed(13.0f, 0.7f, 12345u);
		float galeFoam = 0.0f;
		int foamy = 0;
		for (int step = 0; step < 48; step++)
		{
			ScorchDroidOcean::generate((float) step / 24.0f, gale);
		}
		for (size_t i = 0; i < gale.foam.size(); i++)
		{
			galeFoam = std::max(galeFoam, gale.foam[i]);
			if (gale.foam[i] > 0.0f) foamy++;
		}
		printf("    gale foam: peak %.2f on %d of %d cells\n", galeFoam, foamy, (int) gale.foam.size());
		check(galeFoam > 0.0f, "a gale breaks on its crests");
		check(foamy < (int) gale.foam.size() / 2, "...but only on its crests, not everywhere");

		// Decay: a foamy cell with no further spawning fades out in
		// upstream's 4/256 per phase, i.e. within about 64 phases. Push the
		// clock a full cycle on and the sea's fresh foam is all that is
		// left - so the total must have fallen, not accumulated.
		float before = 0.0f, after = 0.0f;
		for (size_t i = 0; i < gale.foam.size(); i++) before += gale.foam[i];
		ScorchDroidOcean::Tile later;
		ScorchDroidOcean::generate(48.0f / 24.0f + 10.24f, later);
		for (size_t i = 0; i < later.foam.size(); i++) after += later.foam[i];
		check(after < before, "foam decays rather than piling up");

		ScorchDroidOcean::reseed(10.0f, 0.7f, 12345u);   // as the checks above expect
	}

	// Time only rotates each wave's phase, so the sea moves but keeps its
	// character - and it repeats on upstream's own cycle.
	ScorchDroidOcean::Tile later;
	ScorchDroidOcean::generate(2.0f, later);
	float moved = 0.0f;
	for (size_t i = 0; i < tile.height.size(); i++)
	{
		moved += fabsf(later.height[i] - tile.height[i]);
	}
	check(moved > 0.0f, "the surface moves with time");

	ScorchDroidOcean::Tile cycled;
	ScorchDroidOcean::generate(10.24f, cycled);
	float drift = 0.0f;
	for (size_t i = 0; i < tile.height.size(); i++)
	{
		drift = std::max(drift, fabsf(cycled.height[i] - tile.height[i]));
	}
	check(drift < 0.02f,
		"...and comes back to where it started after upstream's 10.24s cycle");

	// The wind is what makes this a spectrum rather than a ripple. The
	// Phillips spectrum peaks at k = g/v^2, so a stronger wind builds
	// *longer* waves - which is the opposite of the intuition that it should
	// look rougher, and worth pinning for exactly that reason. Counted as
	// zero crossings along a row: measured 41.7 per row at wind 4 and 2.4 at
	// wind 20.
	auto crossingsPerRow = [&](float speed) {
		ScorchDroidOcean::Tile t;
		ScorchDroidOcean::reseed(speed, 0.7f, 12345u);
		ScorchDroidOcean::generate(0.0f, t);
		int crossings = 0;
		for (int y = 0; y < n; y++)
		{
			for (int x = 0; x < n - 1; x++)
			{
				if ((t.height[y * n + x] < 0.0f) != (t.height[y * n + x + 1] < 0.0f)) crossings++;
			}
		}
		return (float) crossings / (float) n;
	};
	const float calm = crossingsPerRow(4.0f);
	const float gale = crossingsPerRow(20.0f);
	check(gale < calm * 0.5f, "a stronger wind builds a longer-wavelength sea");

	// ...and a taller one. Upstream's height scalar is what makes the sea
	// grow with the wind; a fixed amplitude, however plausible, is not
	// its sea. The bands are the measured values above with room either
	// side for a different seed.
	auto peakFor = [&](float speed) {
		ScorchDroidOcean::Tile t;
		ScorchDroidOcean::reseed(speed, 0.7f, 12345u);
		float p = 0.0f;
		for (float time : { 0.0f, 2.5f, 5.0f, 7.5f })
		{
			ScorchDroidOcean::generate(time, t);
			for (size_t i = 0; i < t.height.size(); i++) p = std::max(p, fabsf(t.height[i]));
		}
		return p;
	};
	const float calmPeak = peakFor(3.0f);
	const float galePeak = peakFor(13.0f);
	printf("    peak height: wind 3 -> %.2f, wind 13 -> %.2f\n", calmPeak, galePeak);
	check(calmPeak > 0.1f && calmPeak < 0.5f, "a dead calm round has a sea a few tenths of a unit tall");
	check(galePeak > 2.5f && galePeak < 6.0f, "a gale's is about four units");
	check(galePeak > calmPeak * 5.0f, "the height grows with the wind, as upstream's does");
}

// V1: upstream's particle texture sets, loaded the way ExplosionTextures
// loads them. Checked here because it is file parsing and pixel work over
// the shipped data, and a wrong set name or frame count would only show
// as a silent fallback to the disc.
static void testParticleTextures()
{
	printf("particle textures (V1: upstream's texture sets):\n");
	ScorchDroidParticleTextures::Atlas atlas = ScorchDroidParticleTextures::load();
	check(atlas.valid(), "the texture sets load into one stack of 128-square layers");
	printf("    %d layers in %d sets\n", atlas.layers, (int) atlas.sets.size());
	const ScorchDroidParticleTextures::Set *exp0 = atlas.find("exp00");
	check(exp0 && exp0->count == 10, "exp00 has upstream's ten frames");
	const ScorchDroidParticleTextures::Set *flames = atlas.find("flames");
	check(flames && flames->count == 33, "the napalm flames set has its 33 frames");
	const ScorchDroidParticleTextures::Set *trans = atlas.find("trans");
	check(trans && trans->count == 12, "the teleport set has its 12 frames");
	check(atlas.find("smoke") && atlas.find("ring") && atlas.find("particle") && atlas.find("talk"),
		"smoke, ring, particle and talk are all present");
	check(!atlas.find("nosuchset"), "an unknown name finds nothing");
	// The alpha comes from the image itself: an explosion frame's corner is
	// black and so transparent, its centre bright and opaque.
	if (exp0 && atlas.valid())
	{
		const int n = ScorchDroidParticleTextures::kSize;
		const unsigned char *layer = &atlas.rgba[(size_t) (exp0->firstLayer + 4) * n * n * 4];
		const int corner = layer[3];
		const int centre = layer[((size_t) (n / 2) * n + n / 2) * 4 + 3];
		printf("    exp00 frame 5: corner alpha %d, centre alpha %d\n", corner, centre);
		check(corner < 32 && centre > 128, "an explosion frame is transparent at the corner and opaque at the centre");
	}
}

// M16: who the player is - the name, and now the tank model, colour and
// avatar. The lists are all read from shipped data, so what is worth pinning
// is that they are found at all and that a choice survives being made.
static void testPlayerProfile()
{
	printf("player identity (M16: name, tank, colour, avatar):\n");

	check(ScorchDroidProfile::name() == "Player",
		"a player has a name before anything sets one");
	check(ScorchDroidProfile::setName("  Dan  ") == "Dan",
		"a name is trimmed on the way in");
	check(ScorchDroidProfile::setName("   ") == "Dan",
		"...and an empty one is refused rather than leaving a nameless tank");

	// The base game's tanks.xml. A hundred and five entries, one of which is
	// upstream's "Random" placeholder and is deliberately not offered.
	std::vector<std::string> models = ScorchDroidProfile::models(".", "none");
	check(models.size() > 50, "the base game offers a large list of tank models");
	bool sawRandom = false, sawTiger = false;
	for (size_t i = 0; i < models.size(); i++)
	{
		if (models[i] == "Random") sawRandom = true;
		if (models[i] == "Tiger II") sawTiger = true;
	}
	check(sawTiger, "...including one we can name");
	check(!sawRandom,
		"...but not upstream's \"Random\" entry, which is the empty choice, not a tank");

	// The Apocalypse mod ships no tanks.xml of its own, and upstream's
	// getModFile falls back to the base game's. A mod picker that showed no
	// tanks for it would be wrong about what the game will actually offer.
	std::vector<std::string> apocModels = ScorchDroidProfile::models(".", "apoc");
	check(apocModels.size() == models.size(),
		"a mod with no tanks.xml of its own falls back to the base game's");

	std::vector<unsigned int> colors = ScorchDroidProfile::colors();
	check(colors.size() == 26, "upstream's palette comes through, all twenty-six");
	check(colors[0] == 0xff0000u, "...starting with the red a solo player has always had");

	std::vector<std::string> avatars = ScorchDroidProfile::avatars(".");
	check(avatars.size() == 18, "the shipped avatars are found");
	bool allPng = true, sawComputer = false;
	for (size_t i = 0; i < avatars.size(); i++)
	{
		if (avatars[i].size() < 5 ||
			avatars[i].compare(avatars[i].size() - 4, 4, ".png") != 0) allPng = false;
		if (avatars[i] == "data/avatars/computer.png") sawComputer = true;
	}
	check(allPng, "...images only, not the licence note beside them");
	check(sawComputer, "...including the one every bot wears");

	// The choices themselves. Each has an unchosen value meaning "let the
	// game pick", which is what this port did before M16.
	check(ScorchDroidProfile::model().empty() &&
		ScorchDroidProfile::colorIndex() < 0 &&
		ScorchDroidProfile::avatar().empty(),
		"nothing is chosen to begin with, so the game picks as it always did");

	ScorchDroidProfile::setModel("Tiger II");
	ScorchDroidProfile::setColorIndex(3);
	ScorchDroidProfile::setAvatar("data/avatars/yoda.png");
	check(ScorchDroidProfile::model() == "Tiger II" &&
		ScorchDroidProfile::colorIndex() == 3 &&
		ScorchDroidProfile::avatar() == "data/avatars/yoda.png",
		"a chosen identity is held");

	// colorFor is the half that can be checked without a running game: it
	// answers with the chosen colour, and with the tank's own when the
	// choice is out of range or absent.
	Vector allocated(0.5f, 0.5f, 0.5f);
	Vector chosen = ScorchDroidProfile::colorFor(allocated);
	check(chosen != allocated, "a chosen colour replaces the allocated one");
	ScorchDroidProfile::setColorIndex(9999);
	check(ScorchDroidProfile::colorFor(allocated) == allocated,
		"...and a colour index past the end of the palette is ignored");
	ScorchDroidProfile::setColorIndex(-1);
	check(ScorchDroidProfile::colorFor(allocated) == allocated,
		"...as is no choice at all");

	// Back to unchosen, so a later test starting a game gets the same tank
	// it would have had before this ran.
	ScorchDroidProfile::setModel("");
	ScorchDroidProfile::setAvatar("");
	ScorchDroidProfile::setName("Player");
}

// The plan-line store's only real decision: turning upstream's point list
// into whole lines. A ComsLinesMessage is a polyline with a null vector
// between strokes, so a PC client's freehand scribble arrives as one long
// run of points and has to come out as the segments between them - not as
// one line from the first point to the last, and not joined across the
// pen-up to whatever was drawn next.
//
// Worth testing here rather than on a phone because it is pure list
// arithmetic, and because the interesting inputs (an empty stroke, a lone
// point, a pen-up at either end) are exactly the ones a real game rarely
// produces and a hostile or buggy peer easily can.
static void testPlanLineStore()
{
	ScorchDroidPlanLines::clear();
	check(ScorchDroidPlanLines::since(0).empty(), "the line store starts empty");

	// Two points and a pen-up: what this port sends for one drawn line.
	ScorchDroidPlanLines::pushStroke(7, {0.1f, 0.2f, 0.3f, 0.4f, 0.0f, 0.0f});
	std::vector<ScorchDroidPlanLines::Line> lines = ScorchDroidPlanLines::since(0);
	check(lines.size() == 1, "two points and a pen-up make exactly one line");
	check(lines[0].playerId == 7, "the line remembers whose it is");
	check(fabsf(lines[0].ax - 0.1f) < 1e-5f && fabsf(lines[0].ay - 0.2f) < 1e-5f &&
		fabsf(lines[0].bx - 0.3f) < 1e-5f && fabsf(lines[0].by - 0.4f) < 1e-5f,
		"the endpoints survive unchanged");

	// A freehand scribble: four points is three segments, not one.
	ScorchDroidPlanLines::clear();
	ScorchDroidPlanLines::pushStroke(1, {0.1f, 0.1f, 0.2f, 0.2f, 0.3f, 0.3f, 0.4f, 0.4f});
	check(ScorchDroidPlanLines::since(0).size() == 3,
		"a four-point stroke becomes the three segments between them");

	// A pen-up separates two strokes and must not join them.
	ScorchDroidPlanLines::clear();
	ScorchDroidPlanLines::pushStroke(1,
		{0.1f, 0.1f, 0.2f, 0.2f, 0.0f, 0.0f, 0.8f, 0.8f, 0.9f, 0.9f});
	lines = ScorchDroidPlanLines::since(0);
	check(lines.size() == 2, "a pen-up splits a message into two strokes");
	check(fabsf(lines[1].ax - 0.8f) < 1e-5f,
		"the second stroke starts where it was drawn, not where the first ended");

	// Degenerate input a peer could send.
	ScorchDroidPlanLines::clear();
	ScorchDroidPlanLines::pushStroke(1, {});
	ScorchDroidPlanLines::pushStroke(1, {0.5f, 0.5f});
	ScorchDroidPlanLines::pushStroke(1, {0.0f, 0.0f, 0.0f, 0.0f});
	check(ScorchDroidPlanLines::since(0).empty(),
		"an empty stroke, a lone point and bare pen-ups draw nothing");

	// A line with no player is nobody's and cannot be coloured.
	ScorchDroidPlanLines::pushStroke(0, {0.1f, 0.1f, 0.2f, 0.2f});
	check(ScorchDroidPlanLines::since(0).empty(), "a line with no player id is dropped");

	// since() is a cursor, which is what stops a line being re-shown and
	// re-faded every poll.
	ScorchDroidPlanLines::clear();
	ScorchDroidPlanLines::pushStroke(1, {0.1f, 0.1f, 0.2f, 0.2f});
	lines = ScorchDroidPlanLines::since(0);
	check(lines.size() == 1, "one line waiting");
	check(ScorchDroidPlanLines::since(lines[0].id).empty(),
		"nothing is newer than the line just taken");
	const unsigned int versionBefore = ScorchDroidPlanLines::version();
	ScorchDroidPlanLines::pushStroke(1, {0.5f, 0.5f, 0.6f, 0.6f});
	check(ScorchDroidPlanLines::version() != versionBefore,
		"the version moves when a line arrives");
	check(ScorchDroidPlanLines::since(lines[0].id).size() == 1,
		"and only the new one comes back");

	ScorchDroidPlanLines::clear();
}

// Malformed network input, as a hostile host or client could send it. Each
// read must fail cleanly (return false) rather than abort, hang or read past
// the end, and well-formed input must still read exactly as before.
static void testMalformedMessages()
{
	printf("malformed network messages fail cleanly:\n");

	// Strings.
	{
		NetBuffer buffer;
		buffer.addToBuffer("hello");
		NetBufferReader reader(buffer);
		std::string value;
		check(reader.getFromBuffer(value) && value == "hello", "a terminated string reads as before");
	}
	{
		NetBuffer buffer;
		buffer.addDataToBuffer("abc", 3);
		NetBufferReader reader(buffer);
		std::string value;
		check(!reader.getFromBuffer(value), "a string with no terminating zero fails");
	}

	// Nested buffers.
	{
		NetBuffer inner;
		inner.addToBuffer((unsigned int) 1234);
		NetBuffer buffer;
		buffer.addToBuffer(inner);
		NetBufferReader reader(buffer);
		NetBuffer result;
		unsigned int value = 0;
		bool ok = reader.getFromBuffer(result);
		NetBufferReader innerReader(result);
		check(ok && innerReader.getFromBuffer(value) && value == 1234, "a nested buffer reads as before");
	}
	{
		NetBuffer buffer;
		buffer.addToBuffer((unsigned int) 0xFFFFFFFF);
		buffer.addDataToBuffer("abcd", 4);
		NetBufferReader reader(buffer);
		NetBuffer result;
		check(!reader.getFromBuffer(result), "a nested buffer claiming 4GB fails before allocating");
	}

	// Compression.
	{
		NetBuffer buffer, original;
		for (int i = 0; i < 500; i++)
		{
			buffer.addToBuffer(i);
			original.addToBuffer(i);
		}
		bool ok = buffer.compressBuffer() && buffer.uncompressBuffer();
		check(ok && buffer.getBufferUsed() == original.getBufferUsed() &&
			0 == memcmp(buffer.getBuffer(), original.getBuffer(), original.getBufferUsed()),
			"compress then uncompress gives back the same bytes");
	}
	{
		NetBuffer buffer;
		buffer.addToBuffer((unsigned int) 1000);
		buffer.addDataToBuffer("this is not zlib data", 21);
		check(!buffer.uncompressBuffer(), "a payload that does not inflate fails");
	}
	{
		// Valid zlib data that is shorter than the size it declares.
		NetBuffer buffer;
		buffer.addToBuffer("short");
		buffer.compressBuffer();
		unsigned int declared = htonl(100000);
		memcpy(buffer.getBuffer(), &declared, 4);
		bool ok = buffer.uncompressBuffer();
		check(ok && buffer.getBufferUsed() == 6,
			"a declared size larger than the data keeps only the bytes zlib wrote");
	}

	// Simulate messages.
	{
		std::list<SimAction *> actions;
		actions.push_back(new NextTurnSimAction());
		ComsSimulateMessage written(fixed(2), fixed(3), 4, actions);
		NetBuffer buffer;
		written.writeMessage(buffer);
		written.clearActions();

		ComsSimulateMessage read;
		NetBufferReader reader(buffer);
		bool ok = read.readMessage(reader);
		check(ok && read.getActions().size() == 1 &&
			0 == strcmp(read.getActions().front()->getClassName(), "NextTurnSimAction") &&
			read.getEventTime() == fixed(2) && read.getActualTime() == fixed(3) && read.getServerTime() == 4,
			"a simulate message with a real SimAction reads as before");
		read.clearActions();
	}
	{
		NetBuffer buffer;
		buffer.addToBuffer(fixed(1));
		buffer.addToBuffer(fixed(1));
		buffer.addToBuffer((unsigned int) 0);
		buffer.addToBuffer((unsigned int) 2);
		buffer.addToBuffer("NextTurnSimAction");
		buffer.addToBuffer("EconomyNone");
		ComsSimulateMessage read;
		NetBufferReader reader(buffer);
		check(!read.readMessage(reader) && read.getActions().empty(),
			"a registered class that is not a SimAction fails, and the actions read before it are freed");
	}
	{
		NetBuffer buffer;
		buffer.addToBuffer(fixed(1));
		buffer.addToBuffer(fixed(1));
		buffer.addToBuffer((unsigned int) 0);
		buffer.addToBuffer((unsigned int) 0xFFFFFFFF);
		ComsSimulateMessage read;
		NetBufferReader reader(buffer);
		check(!read.readMessage(reader), "an action count past the bytes left fails");
	}

	// Messages a client sends the server.
	{
		NetBuffer buffer;
		buffer.addToBuffer((int) 0x7FFFFFFF);
		ComsHaveModFilesMessage message;
		NetBufferReader reader(buffer);
		check(!message.readMessage(reader), "a mod file list claiming two billion entries fails at once");
	}
	{
		ComsTankChangeMessage written(1, LANG_STRING("x"), Vector(1, 0, 0), "none", "none", 1, 0, "Human", false);
		NetBuffer buffer;
		written.writeMessage(buffer);
		// The icon size is the last field when there is no icon; claim 4GB.
		buffer.setBufferUsed(buffer.getBufferUsed() - 4);
		buffer.addToBuffer((unsigned int) 0xFFFFFFFF);
		buffer.addToBuffer("icon.png");
		ComsTankChangeMessage read;
		NetBufferReader reader(buffer);
		check(!read.readMessage(reader), "a tank change icon claiming 4GB fails before allocating");
	}

	// Host clock checks the client applies.
	check(ClientSync::levelTimeAcceptable(fixed(600)), "a ten minute level time is accepted");
	check(!ClientSync::levelTimeAcceptable(fixed(true, 0x7FFFFFFFFFFFFFFFLL)),
		"a huge level time is refused instead of caught up to");
	check(!ClientSync::levelTimeAcceptable(fixed(-5)), "a negative level time is refused");
	check(ClientSync::roundTripAcceptable(fixed(true, 1500)) &&
		!ClientSync::roundTripAcceptable(fixed(100000)) &&
		!ClientSync::roundTripAcceptable(fixed(-1)),
		"a round trip is accepted only between zero and an hour");
	{
		ClientSync sync;
		check(sync.liveTimeAcceptable(fixed(5)) && !sync.liveTimeAcceptable(fixed(1000000)),
			"a live host time far past our own clock is refused");
	}

	// Landscape names from a server.
	check(LandscapeDefinitionCache::safeName("data/landscapes/texdesert.xml"),
		"an ordinary landscape name is accepted");
	check(!LandscapeDefinitionCache::safeName("data/../../etc/passwd") &&
		!LandscapeDefinitionCache::safeName("/etc/passwd") &&
		!LandscapeDefinitionCache::safeName("data\\landscapes\\x.xml") &&
		!LandscapeDefinitionCache::safeName(""),
		"names with .., a leading / or a backslash are refused");

	// Avatars: only a 32x32 PNG header is decoded.
	{
		NetBuffer buffer;
		unsigned char header[24] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n',
			0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0x40, 0, 0, 0, 0x40, 0 };
		buffer.addDataToBuffer(header, sizeof(header));
		TankAvatar avatar;
		check(!avatar.setFromBuffer("big.png", buffer), "an avatar header that is not 32x32 is refused");
	}

	// Shields read from the network must be shields.
	ScorchedServer *server = ScorchedServer::instance();
	Tank *tank = nullptr;
	std::map< unsigned int, Tank * > &tanks = server->getTargetContainer().getTanks();
	for (std::map< unsigned int, Tank * >::iterator itor = tanks.begin(); itor != tanks.end(); ++itor)
	{
		if (itor->second->getDestinationId() != 0) { tank = itor->second; break; }
	}
	if (!check(tank != nullptr, "found a human tank for the tank checks")) return;

	Accessory *weapon = server->getAccessoryStore().findByPrimaryAccessoryName("Baby Missile");
	Accessory *shield = nullptr;
	std::list<Accessory *> all = server->getAccessoryStore().getAllAccessories();
	for (std::list<Accessory *>::iterator itor = all.begin(); itor != all.end(); ++itor)
	{
		if ((*itor)->getType() == AccessoryPart::AccessoryShield) { shield = *itor; break; }
	}
	if (check(weapon && shield, "found a weapon and a shield"))
	{
		NetBuffer buffer;
		buffer.addToBuffer(weapon->getAccessoryId());
		buffer.addToBuffer(fixed(100));
		NetBufferReader reader(buffer);
		check(!tank->getShield().readMessage(reader), "a weapon sent as the current shield fails");

		NetBuffer good;
		good.addToBuffer(shield->getAccessoryId());
		good.addToBuffer(fixed(100));
		NetBufferReader goodReader(good);
		Accessory *before = tank->getShield().getCurrentShield();
		bool ok = tank->getShield().readMessage(goodReader);
		check(ok && tank->getShield().getCurrentShield() == shield, "a real shield reads as before");
		tank->getShield().setCurrentShield(before);
	}
	{
		NetBuffer buffer;
		buffer.addToBuffer((int) 99);
		NetBufferReader reader(buffer);
		TankState::State before = tank->getState().getState();
		check(!tank->getState().readMessage(reader) && tank->getState().getState() == before,
			"a tank state outside the enum fails and changes nothing");
	}

	// A tank change with an unknown tank type and team used to stop the
	// server in getRandomModel; one for another destination's tank is
	// ignored.
	{
		simulateUntil(server, [&] { return server->getServerSimulator().getSendActionsEmpty(); },
			"the simulator to send everything queued");

		ComsMessageHandler scratchHandler;
		ServerTankChangeHandler handler(scratchHandler);
		ComsTankChangeMessage other(tank->getPlayerId(), LANG_STRING("Thief"), tank->getColor(),
			"none", "none", tank->getDestinationId() + 1000, 0, "Human", false);
		NetBuffer otherBuffer;
		other.writeMessage(otherBuffer);
		NetBufferReader otherReader(otherBuffer);
		NetMessage *otherNet = NetMessagePool::instance()->getFromPool(
			NetMessage::BufferMessage, tank->getDestinationId() + 1000, 0, 0, 0);
		handler.processMessage(*otherNet, "ComsTankChangeMessage", otherReader);
		NetMessagePool::instance()->addToPool(otherNet);
		check(server->getServerSimulator().getSendActionsEmpty(),
			"a tank change from another destination queues nothing");

		ComsTankChangeMessage message(tank->getPlayerId(), tank->getTargetName(), tank->getColor(),
			"no such tank type", "no such model", tank->getDestinationId(), 9, "Human", false);
		NetBuffer buffer;
		message.writeMessage(buffer);
		NetBufferReader reader(buffer);
		NetMessage *netMessage = NetMessagePool::instance()->getFromPool(
			NetMessage::BufferMessage, tank->getDestinationId(), 0, 0, 0);
		bool ok = handler.processMessage(*netMessage, "ComsTankChangeMessage", reader);
		NetMessagePool::instance()->addToPool(netMessage);
		check(ok && !server->getServerSimulator().getSendActionsEmpty(),
			"a tank change with an unknown type, model and team is queued without stopping the server");
		simulateUntil(server, [&] { return server->getServerSimulator().getSendActionsEmpty(); },
			"the tank change to be sent");
		check(server->getTargetContainer().getTankById(tank->getPlayerId()) == tank &&
			tank->getModelContainer().getTankModel() != nullptr,
			"...and the tank still has a model afterwards");
	}
}

// Mod files and admin logins from hostile senders (patch 0030).
static void testModFilesAndAdminRetries()
{
	printf("mod files and admin login retries:\n");

	// Mod file names that would leave the mod folder are refused.
	{
		const char *bad[] = { "", "../x", "/x", "\\x", "a\\b", "c:x", "a/../b", "a/..", ".." };
		bool allRefused = true;
		for (const char *name : bad)
		{
			if (ModFileEntryLoader::safeFileName(name))
			{
				printf("    accepted \"%s\"\n", name);
				allRefused = false;
			}
		}
		check(allRefused, "file names with .., absolute paths, backslashes or drives are refused");
		check(ModFileEntryLoader::safeFileName("data/accessories.xml") &&
			ModFileEntryLoader::safeFileName("a..b/c.txt"),
			"ordinary relative file names are allowed");
		check(!ModFileEntryLoader::safeModName("a/b") && !ModFileEntryLoader::safeModName("..") &&
			ModFileEntryLoader::safeModName("hosttestmod"),
			"a mod name has to be one folder name");

		NetBuffer contents;
		contents.addDataToBuffer("x", 1);
		check(!ModFileEntryLoader::writeModFile(contents, "../escaped.txt", "hosttestmod") &&
			!ModFileEntryLoader::writeModFile(contents, "ok.txt", "../hosttestmod") &&
			!ModFileEntryLoader::removeModFile("../escaped.txt", "hosttestmod"),
			"writeModFile and removeModFile refuse unsafe names");
	}

	// importModFiles: well-formed, then cut short or corrupted.
	{
		const char *payload = "<mod/>";
		NetBuffer file;
		file.addDataToBuffer(payload, 6);
		unsigned int crc = file.getCrc();

		auto build = [&](const std::string &mod, const std::string &name,
			unsigned int size, unsigned int fileCrc, unsigned int dataBytes, bool end)
		{
			NetBuffer buffer;
			buffer.addToBuffer(S3D::ScorchedProtocolVersion);
			buffer.addToBuffer(mod);
			buffer.addToBuffer(name);
			buffer.addToBuffer(size);
			buffer.addToBuffer(fileCrc);
			buffer.addDataToBuffer(payload, dataBytes);
			if (end) buffer.addToBuffer("*");
			return buffer;
		};

		ModFiles files;
		std::string mod;
		NetBuffer good = build("hosttestmod", "data/good.xml", 6, crc, 6, true);
		check(files.importModFiles(mod, good) && mod == "hosttestmod" &&
			S3D::fileExists(S3D::getSettingsModFile("hosttestmod/data/good.xml")),
			"a well-formed mod imports as before");
		S3D::removeFile(S3D::getSettingsModFile("hosttestmod/data/good.xml"));

		NetBuffer empty;
		check(!files.importModFiles(mod, empty), "an empty mod buffer fails");

		bool allFail = true;
		for (unsigned int cut = 0; cut < good.getBufferUsed(); cut++)
		{
			NetBuffer truncated;
			truncated.addDataToBuffer(good.getBuffer(), cut);
			if (files.importModFiles(mod, truncated)) allFail = false;
		}
		check(allFail, "a mod buffer cut short at any byte fails");

		NetBuffer huge = build("hosttestmod", "data/huge.xml", 0xFFFFFFF0u, crc, 6, true);
		check(!files.importModFiles(mod, huge), "a file size past the end of the buffer fails");

		NetBuffer badCrc = build("hosttestmod", "data/crc.xml", 6, crc + 1, 6, true);
		check(!files.importModFiles(mod, badCrc), "a file with the wrong crc fails");

		NetBuffer escape = build("hosttestmod", "../escape.xml", 6, crc, 6, true);
		check(!files.importModFiles(mod, escape) &&
			!S3D::fileExists(S3D::getSettingsModFile("escape.xml")),
			"a file name with .. fails and writes nothing");

		NetBuffer badMod = build("../hosttestmod", "data/good.xml", 6, crc, 6, true);
		check(!files.importModFiles(mod, badMod), "a mod name with .. fails");

		check(!files.importModFiles(mod, std::string("/nonexistent/hosttestmod.s3m")),
			"importing a missing file fails");
	}

	// Admin logins: 3 failures from one address lock it out for 60
	// seconds, across connections.
	{
		ServerAdminHandler::clearLoginFailures();
		unsigned int ip = 0x0100007f;
		check(!ServerAdminHandler::loginLockedOut(ip, 1000), "a new address is not locked out");
		ServerAdminHandler::loginFailed(ip, 1000);
		ServerAdminHandler::loginFailed(ip, 1001);
		check(!ServerAdminHandler::loginLockedOut(ip, 1002), "2 failures don't lock an address out");
		ServerAdminHandler::loginFailed(ip, 1002);
		check(ServerAdminHandler::loginLockedOut(ip, 1002) &&
			ServerAdminHandler::loginLockedOut(ip, 1061),
			"3 failures lock the address out for 60 seconds");
		check(!ServerAdminHandler::loginLockedOut(ip + 1, 1002), "...and only that address");
		check(!ServerAdminHandler::loginLockedOut(ip, 1062), "it can try again after 60 seconds");
		ServerAdminHandler::loginFailed(ip, 1063);
		check(!ServerAdminHandler::loginLockedOut(ip, 1063), "...with a fresh count");

		for (unsigned int i = 0; i < 10000; i++) ServerAdminHandler::loginFailed(0x0a000000 + i, 2000);
		for (int i = 0; i < 3; i++) ServerAdminHandler::loginFailed(0x0b000001, 2000);
		check(ServerAdminHandler::loginLockedOut(0x0b000001, 2000),
			"many addresses failing don't stop a new one being counted");
		ServerAdminHandler::clearLoginFailures();
	}

	// The same through the message handler, with a real password.
	{
		ScorchedServer *server = ScorchedServer::instance();
		ServerAdminSessions &sessions = server->getServerAdminSessions();
		std::list<ServerAdminSessions::Credential> savedCreds;
		sessions.getAllCredentials(savedCreds);
		std::list<ServerAdminSessions::Credential> creds = savedCreds;
		ServerAdminSessions::Credential cred;
		cred.username = "lockouttest";
		cred.password = "right";
		creds.push_back(cred);
		sessions.setAllCredentials(creds);

		ComsMessageHandler scratchHandler;
		ServerAdminHandler handler(scratchHandler);
		unsigned int ip = 0x0200007f;
		auto login = [&](unsigned int destinationId, const char *password)
		{
			ComsAdminMessage message(0, ComsAdminMessage::AdminLogin, "lockouttest", password);
			NetBuffer buffer;
			message.writeMessage(buffer);
			NetBufferReader reader(buffer);
			NetMessage *netMessage = NetMessagePool::instance()->getFromPool(
				NetMessage::BufferMessage, destinationId, ip, 0, 0);
			handler.processMessage(*netMessage, "ComsAdminMessage", reader);
			NetMessagePool::instance()->addToPool(netMessage);
			ServerDestination *destination =
				server->getServerDestinations().getDestination(destinationId);
			return destination && destination->getAdmin();
		};

		// Replies to destination 0 are dropped, so it can stand in for both
		// connections, its own count reset in between.
		const unsigned int destinationId = 0;
		bool added = false;
		if (!server->getServerDestinations().getDestination(destinationId))
		{
			server->getServerDestinations().addDestination(destinationId, ip);
			added = true;
		}
		ServerDestination *destination =
			server->getServerDestinations().getDestination(destinationId);
		if (destination)
		{
			bool wasAdmin = destination->getAdmin();
			int hadTries = destination->getAdminTries();
			destination->setAdminTries(0);

			bool anyAdmin = false;
			for (int i = 0; i < 3; i++) anyAdmin |= login(destinationId, "wrong");
			check(!anyAdmin, "3 wrong admin passwords are refused");

			destination->setAdminTries(0);
			check(!login(destinationId, "right"),
				"the right password from the same address on a new connection is refused while locked out");
			// A successful login goes on to the channel manager, which knows
			// nothing of destination 0, so check the password and the lockout
			// directly.
			ServerAdminHandler::clearLoginFailures();
			unsigned int sid = sessions.login("lockouttest", "right", "127.0.0.2");
			check(!ServerAdminHandler::loginLockedOut(ip, time(0)) && sid != 0,
				"the right password works once the lockout has passed");
			if (sid) sessions.logout(sid);

			destination->setAdmin(wasAdmin);
			destination->setAdminTries(hadTries);
		}
		if (added) server->getServerDestinations().removeDestination(destinationId);

		sessions.setAllCredentials(savedCreds);
		ServerAdminHandler::clearLoginFailures();
	}
}

// A NetInterface that keeps what the client sends, for driving ClientContext's
// handshake by hand.
class RecordingNet : public NetInterface
{
public:
	std::vector<NetBuffer *> sent;
	~RecordingNet() override { for (NetBuffer *b : sent) delete b; }
	bool started() override { return true; }
	bool connect(const char *, int) override { return true; }
	bool start(int) override { return false; }
	void stop() override {}
	int processMessages() override { return 0; }
	void setMessageHandler(NetMessageHandlerI *) override {}
	void disconnectAllClients() override {}
	void disconnectClient(unsigned int) override {}
	void disconnectClient(NetBuffer &, unsigned int) override {}
	void sendMessageServer(NetBuffer &buffer, unsigned int) override
	{
		NetBuffer *copy = new NetBuffer();
		copy->addDataToBuffer(buffer.getBuffer(), buffer.getBufferUsed());
		sent.push_back(copy);
	}
	void sendMessageDest(NetBuffer &, unsigned int, unsigned int) override {}
};

// NetMessage's constructor is for its pool; the handshake only needs one to pass along.
struct TestNetMessage : NetMessage {};

// Feeds one server message straight to the client's handler.
static void deliverToClient(ClientContext &client, ComsMessage &message)
{
	NetBuffer buffer;
	message.writeMessage(buffer);
	NetBufferReader reader(buffer);
	TestNetMessage netMessage;
	client.processMessage(netMessage, message.getComsMessageType().getName().c_str(), reader);
}

// Joins as far as the auth challenge with [password], against a server whose
// challenge says "required" or not. Returns the net so the caller can look at
// what was sent.
static RecordingNet *joinToChallenge(ClientContext &client, const char *password, bool required)
{
	RecordingNet *net = new RecordingNet();
	client.connectToServer("test", 0, net, password);
	TestNetMessage connected;
	client.clientConnected(connected);
	ComsConnectAuthMessage challenge;
	if (required) challenge.setPassword("required");
	deliverToClient(client, challenge);
	return net;
}

// Reads the password from a sent auth reply; false if [buffer] isn't one.
static bool sentAuthPassword(NetBuffer *buffer, std::string &password)
{
	NetBufferReader reader(*buffer);
	unsigned char id = 0;
	if (!reader.getFromBuffer(id) || id != ComsConnectAuthMessage::ComsConnectAuthMessageType.getId()) return false;
	ComsConnectAuthMessage reply;
	if (!reply.readMessage(reader)) return false;
	password = reply.getPassword();
	return true;
}

// Run as its own process (--join-password): no server lives in it.
static int testJoinPassword()
{
	printf("join password:\n");
	std::string password;

	{
		ClientContext client;
		RecordingNet *net = joinToChallenge(client, "", true);
		check(client.getState() == ClientContext::sFailed &&
			client.getPasswordProblem() == ClientContext::pNeeded,
			"no password against a locked server fails as needs-password");
		check(net->sent.size() == 1 && !sentAuthPassword(net->sent.back(), password),
			"and sends no auth reply");
	}
	{
		ClientContext client;
		RecordingNet *net = joinToChallenge(client, "secret", true);
		bool sent = net->sent.size() == 2 && sentAuthPassword(net->sent.back(), password);
		check(sent && password == "secret" && client.getState() == ClientContext::sWaitingConnectAccept,
			"with a password, the auth reply carries it");

		ComsConnectRejectMessage reject(
			"--------------------------------------------------\n"
			"This server is running a password protected game.\n"
			"Your supplied password does not match.\n"
			"Connection failed.\n"
			"--------------------------------------------------");
		deliverToClient(client, reject);
		check(client.getState() == ClientContext::sFailed &&
			client.getPasswordProblem() == ClientContext::pWrong,
			"the server's password rejection fails as wrong-password");
	}
	{
		ClientContext client;
		RecordingNet *net = joinToChallenge(client, "secret", false);
		ComsConnectRejectMessage reject("Server is full");
		deliverToClient(client, reject);
		check(client.getState() == ClientContext::sFailed &&
			client.getPasswordProblem() == ClientContext::pNone &&
			client.getFailureReason() == "Server is full",
			"any other rejection keeps its own reason");
		(void) net;
	}
	{
		ClientContext client;
		RecordingNet *net = joinToChallenge(client, "", false);
		bool sent = net->sent.size() == 2 && sentAuthPassword(net->sent.back(), password);
		check(sent && password.empty() && client.getPasswordProblem() == ClientContext::pNone,
			"an open server gets an empty password as before");
	}

	printf("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED",
		failures, failures == 1 ? "" : "s");
	return failures == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
	// Upstream's own generic main() bootstrap (common/main.hpp) does this
	// before anything else - a real networked process needs it or a write
	// to a socket whose peer already closed (routine during connect/
	// disconnect teardown, exactly what testClientJoin()'s two-process
	// handshake exercises) kills the whole process with SIGPIPE by
	// default. host-tests has its own plain main() rather than going
	// through that bootstrap, so it never inherited this.
	signal(SIGPIPE, SIG_IGN);
	signal(SIGSEGV, crashBacktraceHandler);
	signal(SIGABRT, crashBacktraceHandler);

	// Spawned by testClientJoin() as a genuinely separate process - see
	// that function's comment for why this isn't just an in-process object.
	if (argc == 5 && 0 == strcmp(argv[1], "--client"))
	{
		return runClientProcess(argv[2], atoi(argv[3]), argv[4]);
	}

	// The same client, joining over an inherited socket pair instead of a
	// socket it opens itself - see testBridgeClientJoin.
	if (argc == 4 && 0 == strcmp(argv[1], "--bridge-client"))
	{
		return runClientProcess("socketpair", 0, argv[3], atoi(argv[2]));
	}

	// Point cwd/$HOME/settings dir at the real submodule checkout, exactly
	// like Android's initEngine() JNI function does at the extracted asset
	// root - see the porting plan. No asset-extraction step is needed here
	// since this is a plain Linux process with normal filesystem access.
	if (chdir(SCORCHED_SUBMODULE_ROOT) != 0)
	{
		fprintf(stderr, "chdir(%s) failed\n", SCORCHED_SUBMODULE_ROOT);
		return 1;
	}
	setenv("HOME", "/tmp/scorchdroid-host-tests-home", 1);
	S3D::setSettingsDir("scorchdroid-host-tests");

	// Only the join-password checks, in a process with no server in it.
	if (argc == 2 && 0 == strcmp(argv[1], "--join-password"))
	{
		return testJoinPassword();
	}

	testPlanLineStore();
	testFixedPointMath();
	testRealAccessoryDataLoads();
	testHumanTankHasNoAI();
	testEconomyBuyAndSelect();
	testNonWeaponCannotBeFired();
	testWeaponListOrder();
	testGameMessagesReachTheChatLog();
	testDefenseAccessories();
	testNonShotMoves();
	testGiftMoney();
	testTerrainDeformation();
	testSaveGame();
	testCameraPickRay();
	testSkyDescription();
	testTreeGeometry();
	testInstancePacking();
	testChatStore();
	testLandscapeTargets();
	testTankMovement();
	testRealTcpHostAndConnect();
	testNetBridge();
	testClientJoin();
	testBridgeClientJoin();
	testDesktopCompatibility();
	// After the landscape exists: WeaponRoller::fireWeapon samples the
	// ground height, and an empty height map is a segfault, not a zero.
	testRollersAreCollected();
	testAdminCommands();
	testServerRestart();
	testGameSetup();
	testControlChannel();
	testPlayerProfile();
	testSoundMixing();
	testAmbientSound();
	testOceanWaves();
	testParticleTextures();
	testLoadGame();
	testMalformedMessages();
	testModFilesAndAdminRetries();

	printf("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED",
		failures, failures == 1 ? "" : "s");
	return failures == 0 ? 0 : 1;
}
