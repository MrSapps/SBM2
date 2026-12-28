#include "boss_tables.hpp"

#include <utility>

#include "data.hpp"

namespace boss_tables {
namespace {

using data::Name;

constexpr size_t kMostSteps = 256, kMostPoints = 64, kMostLooks = 16;
constexpr int kPaletteRows = 16;

Tables g_tables;

// Reads one table after the other; the first that makes no sense is the one it complains about.
class Reading {
public:
    explicit Reading(std::string &why) : why_(why) {}
    bool good() const { return good_; }
    // Whose tables come next.
    void of(const char *boss) { boss_ = boss; }

    void read(Point &out, data::Reader &from) const { out.x = int16_t(from.word()); out.y = int16_t(from.word()); }
    void read(Speed &out, data::Reader &from) const { out.x = int16_t(from.word()); out.y = int16_t(from.word()); }
    void read(uint16_t &out, data::Reader &from) const { out = from.word(); }
    void read(uint32_t &out, data::Reader &from) const { out = from.place(); }
    void read(Box &out, data::Reader &from) const {
        constexpr int kBase = 0x1000;           // (it is added to all of them)
        for (int16_t *edge : {&out.left, &out.right, &out.top, &out.bottom}) *edge = int16_t(from.word() - kBase);
    }
    void read(BlastArea &out, data::Reader &from) const {
        for (uint16_t *value : {&out.width, &out.left, &out.height, &out.above}) *value = from.word();
    }
    void read(Ball::Lanes &out, data::Reader &from) const {
        for (Box *box : {&out.ahead, &out.to_its_right, &out.to_its_left}) read(*box, from);
    }
    template <class T, size_t N> void read(std::array<T, N> &out, data::Reader &from) const {
        for (T &one : out) read(one, from);
    }
    template <class T> void read(T &out, Name table) const {
        data::Reader from(data::at(table));
        read(out, from);
    }

    void scene(Scene &out, Name table) {
        data::Reader from(data::at(table));
        while (data::place(from.at())) {
            const uint32_t map = from.place();
            const uint16_t frames = from.word();
            from.skip(1);
            if (out.size() == kMostSteps || !data::holds(map)) return fail("an animation does not end");
            out.push_back({map, frames});
        }
        if (out.empty()) fail("an animation is empty");
    }

    void points(std::vector<Point> &out, Name table) {
        constexpr uint16_t kEnd = 0x8000;
        for (data::Reader from(data::at(table)); data::word(from.at()) != kEnd;) {
            if (out.size() == kMostPoints) return fail("the points where it feels flames do not end");
            read(out.emplace_back(), from);
        }
    }

    void hurt(HurtFlash &out, Name looks, Name between) {
        data::Reader from(data::at(looks));
        do {
            if (out.looks.size() == kMostLooks) return fail("its hurt colours do not end (the last ones are for 0 hit points)");
            HurtFlash::Look &look = out.looks.emplace_back();
            look.hit_points = from.byte();
            rows(look.rows, from.place());
        } while (out.looks.back().hit_points);
        rows(out.between, data::at(between));
    }

    void body(Body &out, Name touch, Name bombs, Name blast, Name looks, Name between) {
        read(out.touch, touch);
        read(out.bombs, bombs);
        read(out.blast, blast);
        hurt(out.hurt, looks, between);
    }

private:
    void rows(std::vector<RowColours> &out, uint32_t list) {
        constexpr uint16_t kFirstRow = 0x2420, kRowBytes = 32;     // (it says where the row lay in the original)
        for (data::Reader from(list); data::word(from.at());) {
            const int row = (from.word() - kFirstRow) / kRowBytes;
            from.skip(1);
            const uint32_t colours = from.place();
            if (out.size() == kPaletteRows || row < 0 || row >= kPaletteRows || !data::holds(colours))
                return fail("its hurt colours make no sense");
            out.push_back({uint8_t(row), colours});
        }
    }

    void fail(const char *what) {
        if (good_) why_ = std::string(boss_) + ": " + what;
        good_ = false;
    }

    std::string &why_;
    const char *boss_ = "the bosses";
    bool good_ = true;
};

void sun(Sun &out, Reading &r) {
    r.of("the first boss");
    r.body(out.body, Name::BossSunBodyBox, Name::BossSunBombBox, Name::BossSunExplosionArea, Name::BossSunHurtFlashTable, Name::BossSunHurtFlashRepeat);
    r.read(out.beside_left, Name::BossSunSightBoxLeft);
    r.read(out.beside_right, Name::BossSunSightBoxRight);
    r.read(out.hand, Name::BossSunHandBox);
}

void dropper(Dropper &out, Reading &r) {
    r.of("the second boss");
    r.body(out.body, Name::BossDropperBox, Name::BossDropperBombBox, Name::BossDropperExplosionArea, Name::BossDropperHurtFlashTable,
           Name::BossDropperHurtFlashRepeat);
    r.read(out.spots, Name::BossDropperSpots);
    r.scene(out.mouth, Name::BossDropperMouthScript);
    for (uint32_t byte = 0; byte < out.landing.size(); byte++) {
        data::Reader from(data::at(Name::BossDropperLandingOffsets) + byte);
        r.read(out.landing[byte], from);
    }
}

void bouncer(Bouncer &out, Reading &r) {
    r.of("the third boss");
    r.body(out.body, Name::BossBouncerBox, Name::BossBouncerThrownBombBox, Name::BossBouncerExplosionArea, Name::BossBouncerHurtFlashTable,
           Name::BossBouncerHurtFlashRepeat);
    r.read(out.part, Name::BossBouncerPartBox);
    std::array<Speed, 16> ring;                 // (every second one is used)
    r.read(ring, Name::BossBouncerRingSpeeds);
    for (size_t shot = 0; shot < out.ring.size(); shot++) out.ring[shot] = ring[2 * shot];
    r.scene(out.chase, Name::BossBouncerChaseScene);
    r.read(out.eye_opening, Name::BossBouncerEyeOpening);       // (it goes on in the looks that come after it)
    r.read(out.eye_looks, Name::BossBouncerEyeLooks);
    r.read(out.eye_chase_looks, Name::BossBouncerEyeChaseLooks);
}

void robot(Robot &out, Reading &r) {
    r.of("the fourth boss");
    r.body(out.body, Name::BossRobotBox, Name::BossRobotThrownBombBox, Name::BossRobotExplosionArea, Name::BossRobotHurtFlashTable,
           Name::BossRobotHurtFlashRepeat);
    r.read(out.sight, Name::BossRobotSightBox);
    r.read(out.animations, Name::BossRobotScripts);
    r.read(out.speeds, Name::BossRobotSpeeds);
    r.read(out.directions, Name::BossRobotDirections);
}

void ball(Ball &out, Reading &r) {
    r.read(out.touch, Name::BossFinalBallTouchBox);
    r.read(out.speeds, Name::BossFinalBallSpeeds);
    r.read(out.ahead, Name::BossFinalBallAhead);
    r.read(out.lanes, Name::BossFinalBallLanes);
    r.read(out.animations, Name::BossFinalBallScripts);
}

void final_boss(Final &out, Reading &r) {
    r.of("the last boss");
    r.body(out.first, Name::BossFinalForm1Box, Name::BossFinalForm1ThrownBombBox, Name::BossFinalForm1ExplosionArea, Name::BossFinalForm1HurtFlashTable,
           Name::BossFinalForm1HurtFlashRepeat);
    r.body(out.second, Name::BossFinalForm2Box, Name::BossFinalForm2ThrownBombBox, Name::BossFinalForm2ExplosionArea, Name::BossFinalForm2HurtFlashTable,
           Name::BossFinalForm2HurtFlashRepeat);
    r.points(out.first_points, Name::BossFinalForm1SenseList);
    r.points(out.second_points, Name::BossFinalForm2SenseList);
    constexpr Name kScenes[] = {Name::BossFinalForm1Scene1, Name::BossFinalForm1Scene2, Name::BossFinalForm1Scene3, Name::BossFinalForm1Scene4};
    for (size_t i = 0; i < out.first_scenes.size(); i++) r.scene(out.first_scenes[i], kScenes[i]);
    r.scene(out.second_scene, Name::BossFinalForm2Scene);
    r.read(out.splits[0], Name::BossFinalSplitArea1);
    r.read(out.splits[1], Name::BossFinalSplitArea2);
    r.read(out.slam, Name::BossFinalForm1SlamBox);
    r.read(out.waypoints, Name::BossFinalWaypoints);
    r.read(out.waypoint_reached, Name::BossFinalWaypointBox);
    constexpr Name kSpeeds[] = {Name::BossFinalForm2Speed1, Name::BossFinalForm2Speed2, Name::BossFinalForm2Speed3};
    for (size_t i = 0; i < out.second_speeds.size(); i++) r.read(out.second_speeds[i], kSpeeds[i]);
    r.read(out.run_directions, Name::BossFinalRunDirections);
    ball(out.ball, r);
}

}  // namespace

const Tables &all() { return g_tables; }

bool read(std::string &why) {
    Tables t{};
    Reading r(why);
    r.points(t.flame_points, Name::BossFlameSenseList);
    r.read(t.heading_speeds, Name::BossHeadingSpeeds);
    sun(t.sun, r);
    dropper(t.dropper, r);
    bouncer(t.bouncer, r);
    robot(t.robot, r);
    final_boss(t.final, r);
    if (r.good()) g_tables = std::move(t);
    return r.good();
}

}  // namespace boss_tables
