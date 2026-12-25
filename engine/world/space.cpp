#include "space.h"
#include "../physics/pacing.h"
#include <algorithm>

namespace qc {
Object *Plan::find(uint32_t object) {
    for (auto &o : objects)
        if (o.id == object) return &o;
    return nullptr;
}

const Object *Plan::find(uint32_t object) const { return const_cast<Plan *>(this)->find(object); }

// Does one change: it sets a value or starts an action.
void Space::run(const Change &c) {
    Properties p;
    if (!c.object)
        describe(p);
    else if (Object *o = plan.find(c.object))
        describe(*o, p);
    auto *i = p.find(c.item);
    if (!i) return; // for example, the object does not exist any more
    if (i->run)
        i->run();
    else if (i->set)
        i->set(c.value);
}

void Space::changesUntil(double t) {
    while (done < plan.changes.size() && plan.changes[done].time <= t) run(plan.changes[done++]);
}

double Space::nextChange() const { return done < plan.changes.size() ? plan.changes[done].time : 1e300; }

// The recorded states of a simulation do not contain the settings. Thus, after a jump on the time line, each
// setting that changes at some time gets its value from the plan again. Actions do not happen again, because
// the recorded state already has their result.
void Space::settingsAt(double t) {
    done = 0;
    while (done < plan.changes.size() && plan.changes[done].time <= t) ++done;
    if (plan.changes.empty()) return;
    Properties p;
    describe(p);
    for (auto &i : p.items) {
        if (!i.set) continue;
        const Value *v = nullptr;
        bool used = false; // is there a change of this setting at any time?
        for (size_t k = 0; k < plan.changes.size(); ++k) {
            auto &c = plan.changes[k];
            if (c.object || c.item != i.id) continue;
            used = true;
            if (k < done) v = &c.value;
        }
        if (!used) continue;
        if (!v) { // no change yet: the value at the start
            auto own = plan.values.find(i.id), normal = usual.find(i.id);
            v = own != plan.values.end() ? &own->second : normal != usual.end() ? &normal->second : nullptr;
        }
        if (v) i.set(*v);
    }
}

// The clock follows the zoom. The picture shows one period of the structures at this distance in about
// six seconds, thus the user always sees movement: hours on a planet, years in a planetary system, and
// millions of years between the galaxies. The limits of the space still hold, thus a scene whose
// calculation cannot run faster simply stays at its top speed.
void Space::holdAtStage() {
    if (motion != MotionStages || atStage || !playing) return;
    if (stage < stageCount() && stageDone(stage)) {
        atStage = true;
        playing = false;
    }
}

void Space::describeMotion(Properties &p, const char *why, const char *because, const char *wiki) {
    p.group("Movement");
    // The short reason stands in the menu itself and not only in the wiki: a person who finds the
    // scene too busy is looking at this control, not reading an article.
    p.fact("why", "Why it moves so much", [why] { return std::string(why); });
    p.choice("motion", "How to show it", motion, {"Full speed", "Slow", "Steady shape", "Stages"},
             {.help = because, .wiki = wiki});
    if (motion == MotionStages && stageCount() > 0) {
        p.fact("stage", "Stage", [this] { return std::string(stageName(std::min(stage, stageCount() - 1))); });
        p.action(
            "gostage", "Go on to the next stage",
            [this] {
                // Past the last stage the number goes one further than the list. The guard in
                // holdAtStage() then never holds again, thus the scene runs on freely to the end.
                ++stage;
                atStage = false;
                playing = true;
            },
            "Runs until the next stage, then stops again");
        p.action("firststage", "Back to the first stage", [this] {
            stage = 0;
            atStage = false;
        });
    }
}

void Space::paceByZoom() {
    if (!followZoom) return;
    const double want = paceOf(viewPeriod(), showTime, second());
    if (want > 0) rate = std::clamp(want, rateMin(), rateMax());
}

} // namespace qc
