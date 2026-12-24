#include "plates.h"
#include "../core/solar.h"
#include <algorithm>

namespace qc {
static const double deg = k::pi / 180;
static const int mapSize = 1024; // pixels for each side of a cube face: 10 km on the ground
static const int filmGrid = 128; // cells for each side of a cube face in the force model: 78 km

// A quaternion in the order that the shader needs.
static vec4 pack(glm::quat q) { return {q.x, q.y, q.z, q.w}; }

// ---------------------------------------------------------------- the maps on the GPU
PlateMaps::~PlateMaps() {
    for (Pair *p : {&drawn, &filmed})
        if (p->n) {
            glDeleteTextures(1, &p->id);
            glDeleteTextures(1, &p->data);
            glDeleteBuffers(1, &p->table);
        }
    if (fbo) glDeleteFramebuffers(1, &fbo);
}

// Makes the two textures and the table of one pair.
void PlateMaps::make(Pair &p, int n) {
    if (p.n == n) return;
    p.n = n;
    auto create = [&](GLuint &t, GLenum format, GLint filter) {
        glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &t);
        glTextureStorage2D(t, 1, format, n, n);
        glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, filter);
        glTextureParameteri(t, GL_TEXTURE_MAG_FILTER, filter);
        for (GLenum side : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
            glTextureParameteri(t, side, GL_CLAMP_TO_EDGE);
    };
    create(p.id, GL_R16UI, GL_NEAREST); // numbers must not be mixed, thus no filter
    create(p.data, GL_RGBA16F, GL_LINEAR);
    glCreateBuffers(1, &p.table);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS); // the filter also reads the next face at the edge of a face
}

// Sends the rotations and colours to the GPU.
void PlateMaps::send(Pair &p, const std::vector<Turn> &t) {
    glNamedBufferData(p.table, GLsizeiptr(t.size() * sizeof(Turn)), t.data(), GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, p.table);
}

// Selects which textures the shader writes to: the numbers, the data, or both.
void PlateMaps::outputs(bool numbers, bool values) const {
    const GLenum list[2] = {numbers ? GLenum(GL_COLOR_ATTACHMENT0) : GLenum(GL_NONE),
                            values ? GLenum(GL_COLOR_ATTACHMENT1) : GLenum(GL_NONE)};
    glNamedFramebufferDrawBuffers(fbo, 2, list);
}

// Draws the six faces. A framebuffer object makes it possible to draw into a texture and not on the screen.
void PlateMaps::drawFaces(Renderer &r, const std::function<void(int)> &face) {
    if (!fbo) glCreateFramebuffers(1, &fbo);
    r.blend(0);
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, drawn.n, drawn.n);
    for (int f = 0; f < 6; ++f) {
        glNamedFramebufferTextureLayer(fbo, GL_COLOR_ATTACHMENT0, drawn.id, 0, f);
        glNamedFramebufferTextureLayer(fbo, GL_COLOR_ATTACHMENT1, drawn.data, 0, f);
        outputs(true, true);
        const GLuint nothing[4] = {65535, 0, 0, 0}; // this number means "no crust piece"
        const float sea[4] = {0, -4600, -1, 0};
        glClearNamedFramebufferuiv(fbo, GL_COLOR, 0, nothing);
        glClearNamedFramebufferfv(fbo, GL_COLOR, 1, sea);
        face(f);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, r.framebuffer());
    glViewport(0, 0, r.w, r.h);
    glEnable(GL_DEPTH_TEST);
}

// Copies triangles to the GPU if they are not there yet.
void PlateMaps::upload(std::unique_ptr<Mesh> &m, const std::vector<Corner> &corners) {
    if (!shapeS) shapeS = std::make_unique<Shader>("plates.vert", "plates.frag");
    if (m) return;
    m = std::make_unique<Mesh>(sizeof(Corner), std::vector<Attribute>{{3, 0}, {3, 12}}, 0);
    m->upload(corners.data(), corners.size(), false);
}

// Makes a strip beside each trench, on the plate that stays on top. There the mountains and volcanoes grow.
// The borders exist for each 5 million years. Two sets with different strengths give a smooth change.
void PlateMaps::arcs(const PlateHistory &h, double age) {
    struct Corner2 {
        vec3 place;
        vec2 info;
    };

    std::vector<Corner2> out;
    const float width = 390 / 6371.f;
    double lower = std::floor(age / 5) * 5, part = (age - lower) / 5;
    for (auto [at, strength] : {std::pair(lower, 1 - part), std::pair(lower + 5, part)}) {
        if (strength < .001) continue;
        for (auto &b : h.borders(at)) {
            if (b.type != BorderTrench || !b.side || b.line.size() < 2) continue;
            auto &l = b.line;
            int n = int(l.size());
            // The inner side of the strip at point i. "Left" is the direction up x forward.
            auto inner = [&](int i) {
                vec3 along = l[std::min(i + 1, n - 1)] - l[std::max(i - 1, 0)],
                     left = glm::normalize(glm::cross(l[i], along) + vec3(1e-9f));
                return glm::normalize(l[i] + left * (b.side == 1 ? width : -width));
            };
            float s = float(strength);
            for (int i = 0; i + 1 < n; ++i) {
                Corner2 a{l[i], {0, s}}, c{l[i + 1], {0, s}}, a2{inner(i), {1, s}}, c2{inner(i + 1), {1, s}};
                out.insert(out.end(), {a, c, a2, a2, c, c2});
            }
        }
    }
    if (!arcM) {
        arcS = std::make_unique<Shader>("arc.vert", "arc.frag");
        arcM = std::make_unique<Mesh>(sizeof(Corner2), std::vector<Attribute>{{3, 0}, {2, 12}}, 0);
    }
    arcM->upload(out.data(), out.size());
}

// Draws the maps for the published model: the pieces of the crust at their old places, and young mountains.
void PlateMaps::past(Renderer &r, const std::vector<Corner> &corners, std::vector<Turn> &turns,
                     const PlateHistory &h, double age) {
    useFilm = false;
    if (drawnAge == age) return; // the map already shows this moment
    drawnAge = age;
    make(drawn, mapSize);
    for (size_t i = 0; i < turns.size(); ++i)
        turns[i].back = pack(glm::quat(glm::inverse(h.rotation(int(i), age))));
    send(drawn, turns);
    upload(crustM, corners);
    arcs(h, age);
    drawFaces(r, [&](int f) {
        shapeS->use();
        shapeS->set("uFace", f);
        shapeS->set("uAge", float(age));
        crustM->draw(GL_TRIANGLES);
        if (!arcM->count) return;
        outputs(false, true);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE); // add the mountains to the data that are there
        arcS->use();
        arcS->set("uFace", f);
        arcM->draw(GL_TRIANGLES);
        r.blend(0);
    });
}

// Draws the maps for the measured motion: today, each plate is at its own place.
void PlateMaps::today(Renderer &r, const std::vector<Corner> &crust, const std::vector<Corner> &plates,
                      const std::vector<Turn> &turns) {
    useFilm = false;
    if (drawnAge == -1) return;
    drawnAge = -1;
    make(drawn, mapSize);
    send(drawn, turns);
    upload(crustM, crust);
    upload(plateM, plates);
    drawFaces(r, [&](int f) {
        shapeS->use();
        shapeS->set("uFace", f);
        shapeS->set("uAge", 0.f);
        outputs(false, true);
        crustM->draw(GL_TRIANGLES);
        outputs(true, false);
        plateM->draw(GL_TRIANGLES);
    });
}

// Copies one frame of the force model into the maps.
void PlateMaps::film(std::shared_ptr<const PlateFrame> f, int n, const std::vector<Turn> &turns) {
    useFilm = true;
    make(filmed, n);
    send(filmed, turns);
    if (uploaded == f) return;
    uploaded = f;
    size_t cells = f->id.size();
    std::vector<uint16_t> id(cells);
    std::vector<vec4> data(cells);
    for (size_t c = 0; c < cells; ++c) {
        id[c] = f->id[c];
        data[c] = {f->change[c], f->height[c], f->age[c] == 255 ? 400 : f->age[c], f->volcano[c] / 255.f};
    }
    for (int face = 0; face < 6; ++face) {
        size_t first = size_t(face) * n * n;
        glTextureSubImage3D(filmed.id, 0, 0, 0, face, n, n, 1, GL_RED_INTEGER, GL_UNSIGNED_SHORT, &id[first]);
        glTextureSubImage3D(filmed.data, 0, 0, 0, face, n, n, 1, GL_RGBA, GL_FLOAT, &data[first]);
    }
}

// Tells the planet shader which maps it must read.
void PlateMaps::apply(PlanetLook &p) const {
    const Pair &m = useFilm ? filmed : drawn;
    p.plateId = m.id;
    p.plateData = m.data;
    p.plateTable = m.table;
    p.plateCell = float(k::pi / 2 / m.n * (useFilm ? 1 : 1.6));
}

// ---------------------------------------------------------------- the data
// Places that the program can name and follow through the time.
struct Spot {
    const char *name;
    double lon, lat;
    bool city;
    int plate = -1; // index in PlateHistory
    float from = 0; // the crust exists since this time (Ma ago)
};

// Values for the question "can the plates move?" Heat flow: Davies and Davies 2010 (Earth), and models of the
// other planets. All values for the other planets have large errors.
struct World {
    const char *name;
    double heat;                   // heat from the inside, W/m2
    double surface, mantle, depth; // temperatures in K, depth of the mantle in km
    double gravity, water, radius; // m/s2, 1 = as wet as the Earth, km
};

static const World worlds[] = {{"Mercury", .025, 440, 1650, 400, 3.7, 0, 2440},
                               {"Venus", .031, 737, 1700, 2900, 8.87, 0, 6052},
                               {"Earth", .087, 288, 1600, 2890, 9.81, 1, 6371},
                               {"Moon", .012, 250, 1350, 1200, 1.62, 0, 1737},
                               {"Mars", .019, 210, 1500, 1700, 3.71, .1, 3390}};

// Finds a planet in the table. The result is null for a planet without a rock surface.
static const World *worldOf(const std::string &name) {
    for (auto &w : worlds)
        if (name == w.name) return &w;
    return nullptr;
}

// Key moments in the history of the Earth. The camera looks at the place that has these coordinates today.
struct Moment {
    double time;
    const char *name, *text;
    double lon, lat;
};

static const Moment momentList[] = {
    {-1000, "Rodinia",
     "Almost all land is one continent with the name Rodinia. North America is in its centre. "
     "There are no land plants, thus the rock is bare.",
     -100, 45},
    {-700, "Snowball Earth",
     "Ice covers the land and the sea, also at the equator. This ice age is 717 to 661 "
     "million years old.",
     -100, 45},
    {-540, "Many new animals",
     "The first animals with shells and legs live in the warm seas. The land is still "
     "empty.",
     20, 5},
    {-430, "Scotland meets England",
     "The Iapetus Ocean closes. The Caledonian mountains grow in Scotland, "
     "Norway and Greenland.",
     -4, 56.5},
    {-320, "Pangaea grows",
     "Africa hits North America. The Appalachian mountains grow, and forests make the "
     "coal of Europe.",
     -80, 37},
    {-250, "Pangaea",
     "One continent from pole to pole. Very large eruptions in Siberia change the climate, and "
     "most animal species disappear.",
     0, 15},
    {-180, "The Atlantic opens", "North America leaves Africa. New sea floor grows between them.", -60, 32},
    {-130, "South America leaves Africa",
     "A hot plume from the mantle helps to break the continent. The coasts "
     "still fit together today.",
     -36, -15},
    {-90, "High sea level",
     "The sea is about 170 m higher than today. A sea divides North America into two "
     "parts.",
     -100, 42},
    {-66, "The end of the dinosaurs",
     "An asteroid with a diameter of 10 km hits Mexico. India moves north with about "
     "150 mm each year, nine times faster than Africa.",
     -89.5, 21.3},
    {-50, "India meets Asia",
     "The collision starts to lift the Himalaya and Tibet. This movement continues "
     "today.",
     79, 26},
    {-25, "The Red Sea opens", "Arabia leaves Africa. The ice of Antarctica is only nine million years old.",
     44, 16},
    {0, "Today", "The measured motion of 52 plates is the start of the force model for the future.", -20, 25},
    {50, "In 50 million years",
     "This is one possible future. The program calculates the forces on each plate.", 15, 20},
    {250, "In 250 million years",
     "The force model usually makes a new supercontinent. The result depends on "
     "small events, thus each future is different.",
     0, 10}};

struct Tectonics::Data {
    bool ok = false;
    PlateHistory past;
    PlatesNow now;
    EarthHeights heights;
    std::shared_ptr<const CubeGrid> grid;
    std::vector<PlateMaps::Corner> crust, plates;     // triangles
    std::vector<PlateMaps::Turn> pastTurns, nowTurns; // colours, and rotations that change with the time
    std::vector<Spot> spots;

    struct Anchor { // a point on the crust. An arrow shows its speed
        dvec3 place;
        int plate, plateNow;
        float from;
    };

    std::vector<Anchor> anchors;
    std::vector<int>
        upper; // for each border step of today: side of the plate on top (1 left, 2 right, 0 none)

    struct Quake {
        double jd;
        vec3 at;
        float depth, size;
    };

    std::vector<Quake> quakes; // in the order of time
    std::vector<vec3> volcanoes;
    EarthStart start; // the state of today for the force model. The thread of the film calculates it once
};

// Colours of the plates. The large plates have fixed colours, so that neighbours look different. The other
// plates get colours that are far apart on the colour circle ("golden ratio").
static vec3 plateColour(int n, const std::string &code = "") {
    static const std::map<std::string, float> hues{
        {"PA", .58f}, {"NA", .08f}, {"EU", .33f}, {"AF", .14f}, {"AN", .74f}, {"AU", .97f}, {"SA", .45f},
        {"SO", .24f}, {"NZ", .02f}, {"IN", .64f}, {"SU", .82f}, {"PS", .12f}, {"AR", .93f}, {"OK", .50f},
        {"AM", .19f}, {"YA", .55f}, {"CA", .70f}, {"CO", .88f}, {"SC", .28f}};
    auto i = hues.find(code);
    float h = i != hues.end() ? i->second : float(std::fmod(n * .6180339887 + .31, 1.)), s = .72f;
    vec3 c;
    for (int a = 0; a < 3; ++a) { // from hue, saturation and value to red, green and blue
        float x = std::abs(std::fmod(h + (a == 0 ? 1.f : a == 1 ? 2 / 3.f : 1 / 3.f), 1.f) * 6 - 3) - 1;
        c[a] = std::pow(1 - s + s * std::clamp(x, 0.f, 1.f), 2.2f);
    }
    return c;
}

// Reads all files and prepares the triangles. This needs about one second, thus a background thread does it.
static std::shared_ptr<Tectonics::Data> readPlates();

// ---------------------------------------------------------------- clock
Tectonics::Tectonics(App &a) : app(a) {}

Tectonics::~Tectonics() { film.stop(); }

// To read and prepare the files needs some tenths of a second. A second thread does this, thus the picture
// does not stop.
bool Tectonics::ready(bool wait) {
    if (data) return data->ok;
    if (!loading.valid()) loading = std::async(std::launch::async, readPlates);
    if (!wait && loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    try {
        data = loading.get(); // an error of the other thread also comes out here
    } catch (const std::exception &e) {
        printf("The plate data are damaged: %s\n", e.what());
        data = std::make_shared<Data>(); // "not ok": the menu then shows a note
    }
    return data->ok;
}

// Reads all files, cuts the shapes into triangles and prepares the names. This runs in its own thread.
static std::shared_ptr<Tectonics::Data> readPlates() {
    auto d = std::make_shared<Tectonics::Data>();
    std::string dir = findPath("data");
    if (!d->now.load(dir) || !d->past.load(dir) || !d->heights.load(dir)) return d;
    d->grid = std::make_shared<CubeGrid>(filmGrid);

    // The GPU draws only triangles, thus each outline is cut into triangles.
    auto cut = [](std::vector<PlateMaps::Corner> &out, const std::vector<PlateShape> &shapes, bool land,
                  bool always) {
        std::vector<std::vector<uint32_t>> parts(shapes.size());
        parallelFor(
            int(shapes.size()),
            [&](int a, int b) {
                for (int i = a; i < b; ++i)
                    if (shapes[i].land == land) parts[i] = triangulate(shapes[i].ring);
            },
            8);
        for (size_t i = 0; i < shapes.size(); ++i)
            for (uint32_t c : parts[i])
                out.push_back({shapes[i].ring[c], float(shapes[i].plate), always ? 1e9f : shapes[i].from,
                               land ? 1.f : 0.f});
    };
    cut(d->crust, d->past.shapes, false, false); // first the sea floor, then the continents above it
    cut(d->crust, d->past.shapes, true, false);
    cut(d->plates, d->now.shapes, false, true);

    // Colours. A plate of the past gets the colour of the plate that carries its crust today.
    const vec4 rest(0, 0, 0, 1); // the rotation "do not turn"
    d->nowTurns.assign(std::max(d->past.ids.size(), d->now.plates.size()),
                       {rest, rest, vec4(.4f, .4f, .4f, 0)});
    for (size_t i = 0; i < d->now.plates.size(); ++i)
        d->nowTurns[i].colour = vec4(plateColour(int(i), d->now.plates[i].code), 0);
    d->pastTurns.assign(d->past.ids.size(), {rest, rest, vec4(.4f, .4f, .4f, 0)});
    std::vector<float> widest(d->past.ids.size(), 2);
    for (auto &s : d->past.shapes) {
        if (s.reach >= widest[s.plate]) continue; // use only the largest piece of each plate
        widest[s.plate] = s.reach;
        int n = d->now.plateAt(s.centre);
        float bright = .75f + .5f * float(hash64(uint64_t(s.plate)) % 100) / 100;
        if (n >= 0) d->pastTurns[s.plate].colour = vec4(vec3(d->nowTurns[n].colour) * bright, 0);
    }

    d->spots = {{"North America", -100, 50, false},
                {"South America", -58, -12, false},
                {"Africa", 20, 5, false},
                {"Europe", 22, 50, false},
                {"Siberia", 100, 64, false},
                {"China", 110, 32, false},
                {"India", 78, 22, false},
                {"Arabia", 46, 23, false},
                {"Australia", 134, -25, false},
                {"Antarctica", 60, -78, false},
                {"Greenland", -42, 72, false},
                {"Madagascar", 46.5, -19, false},
                {"Mexico", -102, 24, false},
                {"Edinburgh", -3.19, 55.95, true},
                {"New York", -74, 40.71, true},
                {"Los Angeles", -118.24, 34.05, true},
                {"Rio de Janeiro", -43.2, -22.9, true},
                {"Cairo", 31.24, 30.04, true},
                {"Cape Town", 18.42, -33.92, true},
                {"Moscow", 37.62, 55.76, true},
                {"Mumbai", 72.88, 19.08, true},
                {"Beijing", 116.4, 39.9, true},
                {"Tokyo", 139.7, 35.7, true},
                {"Sydney", 151.2, -33.87, true},
                {"Reykjavik", -21.9, 64.13, true}};
    for (auto &s : d->spots)
        if (int i = d->past.shapeAt(onGlobe(s.lon, s.lat), 0); i >= 0) {
            s.plate = d->past.shapes[i].plate;
            s.from = d->past.shapes[i].from;
        }

    // Points with equal distances on the globe ("Fibonacci sphere"): each point is one step to the south and
    // 137.5 degrees to the east of the point before it.
    const int count = 420;
    for (int i = 0; i < count; ++i) {
        double z = 1 - (2. * i + 1) / count, a = i * 2.39996323, s = std::sqrt(1 - z * z);
        dvec3 p(s * std::cos(a), s * std::sin(a), z);
        int shape = d->past.shapeAt(p, 0);
        d->anchors.push_back({p, shape < 0 ? -1 : d->past.shapes[shape].plate, d->now.plateAt(p),
                              shape < 0 ? -1.f : d->past.shapes[shape].from});
    }

    // On which side of each trench is the plate that stays on top? Look at a point 1 degree to the left.
    for (auto &s : d->now.steps) {
        int side = 0;
        if (s.type == "SUB" && s.plates.size() >= 5) {
            std::string top = s.plates[2] == '/' ? s.plates.substr(0, 2) : s.plates.substr(3, 2);
            vec3 m = glm::normalize(s.a + s.b), left = glm::normalize(glm::cross(m, s.b - s.a) + vec3(1e-9f));
            int n = d->now.plateAt(glm::normalize(m + left * .017f));
            side = n >= 0 && d->now.plates[n].code == top ? 1 : 2;
        }
        d->upper.push_back(side);
    }
    for (auto &r : readCsv(dir + "/earthquakes.csv"))
        if (r.size() >= 5)
            d->quakes.push_back({toNumber(r[0]), vec3(onGlobe(toNumber(r[1]), toNumber(r[2]))),
                                 float(toNumber(r[3])), float(toNumber(r[4]))});
    std::sort(d->quakes.begin(), d->quakes.end(), [](auto &a, auto &b) { return a.jd < b.jd; });
    for (auto &r : readCsv(dir + "/volcanoes.csv"))
        if (r.size() >= 4) d->volcanoes.push_back(vec3(onGlobe(toNumber(r[2]), toNumber(r[3]))));
    d->ok = true;
    return d;
}

// The axis of the Earth moves like a slow spinning top: one turn in 26 000 years ("precession"). Its mean
// direction is the pole of the orbit. Thus the globe stands upright when the clock counts millions of years.
static mat3 upright(const mat3 &rotation) {
    float a = std::atan2(rotation[0].y, rotation[0].x);
    return mat3(vec3(std::cos(a), std::sin(a), 0), vec3(-std::sin(a), std::cos(a), 0), vec3(0, 0, 1));
}

// Starts the geological clock for a planet and holds its globe in the present orientation.
void Tectonics::open(const std::string &planet, const mat3 &rotation) {
    if (!ready(true)) return;
    if (body != planet) time = 0;
    body = planet;
    on = true;
    still = false;
    axes = upright(rotation);
    if (filmBody != body) startFilm();
}

// Starts the force model in a background thread. It calculates 250 million years in some seconds.
void Tectonics::startFilm() {
    filmBody = body;
    built = trailEnd = -1e300;
    PlateWorld::Settings s;
    s.pull = pull;
    s.drag = drag;
    s.changes = changes;
    s.earth = earth();
    const World w = *worldOf(body);
    s.radius = w.radius;
    s.gravity = w.gravity;
    if (!s.earth) { // the weight of the sinking plates, compared with the Earth
        auto force = [](const World &x, double heatFactor, double wet) {
            return plateBudget(x.heat * heatFactor, x.surface, x.mantle, x.depth, x.gravity, wet).pull;
        };
        s.pull *=
            std::clamp(force(w, heat, water < 0 ? w.water : water) / force(*worldOf("Earth"), 1, 1), .3, 3.);
    }
    film.start(
        [d = data, s, number = seed](const std::atomic<bool> &quit) -> std::unique_ptr<PlateWorld> {
            if (s.earth) {
                // The preparation needs up to one second. If the player closes the clock before its end, the
                // result is not complete: throw it away and do it again the next time.
                if (d->start.cells.empty()) {
                    auto start = earthToday(*d->grid, d->now, d->past, d->heights, &quit);
                    if (quit) return nullptr;
                    d->start = std::move(start);
                }
                return std::make_unique<PlateWorld>(d->grid, s, d->start.cells, d->start.spins, number,
                                                    d->start.slabs);
            }
            return randomWorld(d->grid, s, 12, number);
        },
        tMax());
}

// The time in the picture. It cannot be later than the last calculated frame.
double Tectonics::shown() const {
    return time > 0 ? std::min(time, std::max(0., film.ready())) : std::max(time, tMin());
}

bool Tectonics::late() const { return on && time > film.ready() + 1e-6 && film.ready() < tMax(); }

// Moves the clock. At the end of the range, it stops.
void Tectonics::update(double dt, bool &playing) {
    if (!on) return;
    if (playing && !late()) time += rate * dt;
    if (time >= tMax()) {
        time = tMax();
        playing = false;
    }
    time = std::max(time, tMin());
}

// The text beside the time slider.
std::string Tectonics::timeText(double t) const {
    char b[96];
    if (std::abs(t) < .05)
        snprintf(b, 96, "Today");
    else if (t < 0)
        snprintf(b, 96, "%.1f million years ago  (%s)", -t, periodName(t));
    else
        snprintf(b, 96, "%.1f million years in the future", t);
    return b;
}

// The number of the key moments in the menu.
int Tectonics::moments() { return int(std::size(momentList)); }

// Goes to a key moment and asks the camera to look at the correct place.
void Tectonics::moment(int number) {
    if (number < 0 || number >= moments() || !ready(true)) return;
    const Moment &m = momentList[number];
    time = m.time;
    // Turn the camera to the place where the crust of these coordinates was at this time.
    dvec3 p = onGlobe(m.lon, m.lat);
    int shape = m.time < 0 ? data->past.shapeAt(p, 0) : -1;
    if (shape >= 0) p = data->past.rotation(data->past.shapes[shape].plate, -m.time) * p;
    lookAt = vec3(p);
}

// The rotation of a plate at time t, which is between the frames a and b.
static glm::quat turnAt(const PlateFrame &a, const PlateFrame &b, double t, int plate, bool second) {
    auto &m = (second ? b : a).plates[plate], &other = (second ? a : b).plates[plate];
    if (m.serial == other.serial && b.time > a.time)
        return glm::slerp(a.plates[plate].turn, b.plates[plate].turn,
                          float((t - a.time) / (b.time - a.time)));
    // The plate exists only in one of the frames: turn it with its speed.
    vec3 w = m.spin * float(t - (second ? b : a).time);
    float angle = glm::length(w);
    return angle > 1e-9f ? glm::angleAxis(angle, w / angle) * m.turn : m.turn;
}

// Is the second frame nearer to the time t?
static bool secondFrame(const PlateFrame &a, const PlateFrame &b, double t) {
    return t - a.time > b.time - t;
}

// Finds the place of a city at the time t: with the published model in the past, with the film in the future.
bool Tectonics::placeAt(int spot, double t, vec3 &out) const {
    const Spot &s = data->spots[spot];
    dvec3 today = onGlobe(s.lon, s.lat);
    if (t <= 0) {
        if (s.plate < 0 || s.from < -t) return false;
        out = vec3(data->past.rotation(s.plate, -t) * today);
        return true;
    }
    if (filmBody != "Earth") return false;
    auto [a, b] = film.around(t);
    if (!a) return false;
    bool second = secondFrame(*a, *b, t);
    const PlateFrame &f = second ? *b : *a;
    // Each part of the crust has its own rotation since the start. Find the part that carries this place.
    for (size_t i = 0; i < f.parts.size(); ++i) {
        auto &part = f.parts[i];
        if (part.fresh) continue;
        vec3 p = glm::inverse(part.back) * vec3(today);
        if (f.id[data->grid->at(p)] != i) continue;
        out = turnAt(*a, *b, t, part.plate, second) * (glm::inverse(f.plates[part.plate].turn) * p);
        return true;
    }
    return false; // the place is below another plate
}

// ---------------------------------------------------------------- picture
void Tectonics::prepare(bool overlayOn) {
    mode = 0;
    if (!ready()) return;
    double t = 0;
    if (!on) {
        body = "Earth";
        if (app.ov.plateColours || app.ov.seaFloor) {
            maps.today(app.r, data->crust, data->plates, data->nowTurns);
            mode = 3;
        }
    } else {
        t = shown();
        std::shared_ptr<const PlateFrame> a, b;
        if ((t > 0 || !earth()) && filmBody == body) std::tie(a, b) = film.around(t);
        if (a) {
            // Use the nearest frame of the film. "drift" is the motion since this frame.
            bool second = secondFrame(*a, *b, t);
            auto &f = second ? b : a;
            turns.clear();
            for (auto &part : f->parts) {
                auto &plate = f->plates[part.plate];
                glm::quat drift = plate.turn * glm::inverse(turnAt(*a, *b, t, part.plate, second));
                int number = plate.serial - 1; // the first plates are the plates of today
                bool old = earth() && number < int(data->now.plates.size());
                turns.push_back({pack(part.back * drift), pack(drift),
                                 vec4(plateColour(number, old ? data->now.plates[number].code : ""),
                                      part.fresh ? 1 : 0)});
            }
            maps.film(f, filmGrid, turns);
            mode = 2;
        } else if (earth()) {
            maps.past(app.r, data->crust, data->pastTurns, data->past, std::max(0., -t));
            mode = 1;
        }
    }
    int kind = on ? mode : 3;
    if (overlayOn && (built != t || builtMode != kind)) {
        built = t;
        builtMode = kind;
        buildOverlay(t);
    }
}

// Adds the plates, the climate and the display options to the picture of a planet.
void Tectonics::look(const std::string &name, PlanetLook &p) const {
    if (!mode || name != body) return;
    maps.apply(p);
    p.plates = mode;
    p.plateColours = app.ov.plateColours ? 1.f : 0.f;
    p.seaFloor = app.ov.seaFloor && earth();
    if (p.seaFloor) p.clouds = 0;
    if (mode == 3) return;
    double t = shown(), age = std::max(0., -t);
    if (!earth()) {
        p.geo = {0, 1, 0, 1};
        return;
    }
    Climate c = pastClimate(age);
    auto sine = [](double lat) { return lat > 90 ? 2.f : lat <= 0 ? -1.f : float(std::sin(lat * deg)); };
    p.geo = {float(c.sea), float(std::exp(-age / 45)), float(c.plants),
             float(std::exp(-(age / 160 + std::max(0., t) / 220)) * c.plants)};
    p.ice = {sine(c.iceNorth), sine(c.iceSouth), float(std::clamp(std::abs(t) / 4, 0., 1.))};
    // The sinking plate below North America pulled the surface down, thus the sea came into the continent.
    p.basin = float(1150 * std::clamp((105 - age) / 8, 0., 1.) * std::clamp((age - 66) / 8, 0., 1.));
    p.clouds *= c.iceSouth <= 0 ? .25f : .5f; // fewer clouds, so that the land is visible
    p.cloudShift += float(std::fmod(app.wall * .0004, 1.));
}

// ---------------------------------------------------------------- overlay
// Small triangles on a trench point to the plate that stays on top, as on geological maps. `rest` is the
// distance to the next triangle.
void Tectonics::addTeeth(vec3 a, vec3 b, int side, float weight, double &rest) {
    const float step = .045f, half = .011f, high = .021f; // radians
    float l = glm::distance(a, b);
    if (l < 1e-6f || l > .5f) return;
    vec3 along = (b - a) / l;
    for (; rest < l; rest += step) {
        vec3 m = glm::normalize(a + along * float(rest)),
             tip = glm::normalize(m + glm::normalize(glm::cross(m, along)) * (side == 1 ? high : -high));
        lines.push_back({glm::normalize(m - along * half), tip, BorderTrench, weight});
        lines.push_back({tip, glm::normalize(m + along * half), BorderTrench, weight});
    }
    rest -= l;
}

// Collects the borders, arrows and names for one time. All places are in the axes of the planet.
void Tectonics::buildOverlay(double t) {
    lines.clear();
    arrows.clear();
    labels.clear();
    double rest = 0;
    if (!on) { // the plates of today, from Bird (2003)
        for (size_t i = 0; i < data->now.steps.size(); ++i) {
            auto &s = data->now.steps[i];
            lines.push_back({s.a, s.b, s.kind, 1});
            if (data->upper[i]) addTeeth(s.a, s.b, data->upper[i], 1, rest);
        }
        for (auto &q : data->anchors)
            if (q.plateNow >= 0)
                arrows.push_back({vec3(q.place), vec3(data->now.velocity(q.plateNow, q.place))});
        std::vector<const PlateShape *> largest(data->now.plates.size());
        for (auto &s : data->now.shapes)
            if (!largest[s.plate] || s.reach < largest[s.plate]->reach) largest[s.plate] = &s;
        for (size_t i = 0; i < largest.size(); ++i)
            if (largest[i]) {
                auto &p = data->now.plates[i];
                char b[96];
                snprintf(b, 96, "%s plate, %.0f mm/year", p.name.c_str(),
                         glm::length(data->now.velocity(int(i), largest[i]->centre)));
                labels.push_back({largest[i]->centre, b, float(p.area)});
            }
        return;
    }
    if (mode == 1) { // the published past
        double age = std::max(0., -t), lower = std::floor(age / 5) * 5, part = (age - lower) / 5;
        for (auto [at, w] : {std::pair(lower, 1 - part), std::pair(lower + 5, part)}) {
            if (w < .02) continue;
            for (auto &b : data->past.borders(at)) {
                rest = .02;
                for (size_t i = 0; i + 1 < b.line.size(); ++i) {
                    lines.push_back({b.line[i], b.line[i + 1], b.type, float(w)});
                    if (b.type == BorderTrench && b.side)
                        addTeeth(b.line[i], b.line[i + 1], b.side, float(w), rest);
                }
            }
        }
        // The speed is the distance between the places now and one million years earlier.
        double other = age + 1 <= data->past.oldest ? age + 1 : age - 1;
        std::map<int, std::pair<dquat, dquat>> turn;
        for (auto &q : data->anchors) {
            if (q.plate < 0 || q.from < std::max(age, other)) continue;
            auto [i, isNew] = turn.try_emplace(q.plate);
            if (isNew) i->second = {data->past.rotation(q.plate, age), data->past.rotation(q.plate, other)};
            dvec3 p = i->second.first * q.place, before = i->second.second * q.place;
            arrows.push_back({vec3(p), vec3((p - before) * (6371 / (other - age)))});
        }
    } else if (mode == 2) { // the force model
        auto [a, b] = film.around(t);
        const PlateFrame &f = secondFrame(*a, *b, t) ? *b : *a;
        const float radius = float(worldOf(body)->radius);
        for (auto &m : f.marks) {
            vec3 half = glm::cross(m.mid, m.across) * (m.length / radius / 2);
            lines.push_back({m.mid - half, m.mid + half, m.type, 1});
            // The line goes from -half to +half. Its left side is mid x (mid x across) = -across.
            if (m.type == BorderTrench && m.side) addTeeth(m.mid - half, m.mid + half, m.side, 1, rest);
        }
        for (auto &q : data->anchors) {
            vec3 p(q.place);
            auto &part = f.parts[f.id[data->grid->at(p)]];
            arrows.push_back({p, glm::cross(f.plates[part.plate].spin, p) * radius});
        }
    }
    if (earth())
        for (int i = 0; i < int(data->spots.size()); ++i) {
            vec3 p;
            if (!data->spots[i].city && placeAt(i, t, p)) labels.push_back({p, data->spots[i].name, 1});
        }
}

// Draws the borders, the arrows, the names, the volcanoes and the earthquakes on the globe.
void Tectonics::overlay(const View &v, dvec3 centre, const mat3 &rot, double radius, double jd,
                        double daysPerSecond) {
    if (!data || !data->ok || (on && !mode)) return;
    auto &r = app.r;
    float px = v.pixels(radius, glm::distance(centre, v.eye));
    if (px < 40) return;
    auto world = [&](vec3 q, double height = 1.004) { return centre + dvec3(rot * q) * (radius * height); };
    auto at = [&](vec3 q, double height = 1.004) { return v.rel(world(q, height)); };
    vec3 eye = glm::transpose(rot) * vec3((v.eye - centre) / radius); // the camera in the axes of the planet
    auto front = [&](vec3 q) { return glm::dot(eye - q, q) > 0; };    // is this side visible?

    static const vec3 colour[] = {
        {.55f, .6f, .7f}, {1, .72f, .12f}, {1, .16f, .10f}, {.95f, .3f, 1}, {.5f, .8f, 1}};
    for (auto &l : lines) {
        if (!front(l.a) && !front(l.b)) continue;
        vec4 c(colour[l.type] * 1.25f, (l.type == BorderOther ? .45f : .95f) * l.weight);
        r.line(at(l.a), at(l.b), c, c, l.type == BorderOther ? 1.4f : 2.4f);
    }
    // Arrows: 100 mm per year = 11 degrees on the globe
    for (auto &a : arrows) {
        float speed = glm::length(a.move);
        if (speed < 2 || !front(a.at)) continue;
        vec3 dir = a.move / speed, side = glm::cross(a.at, dir);
        float l = std::min(speed * .0019f, .34f);
        vec4 c(.85f, .95f, 1, .75f);
        vec3 last = a.at, tip = glm::normalize(a.at + dir * l);
        for (int i = 1; i <= 3; ++i) { // three parts, because the globe is round
            vec3 q = glm::normalize(a.at + dir * (l * i / 3));
            r.line(at(last, 1.006), at(q, 1.006), vec4(vec3(c), c.a * (i == 1 ? .3f : 1.f)), c, 1.7f);
            last = q;
        }
        float h = std::min(.014f, l * .5f);
        for (float s : {-1.f, 1.f})
            r.line(at(tip, 1.006), at(glm::normalize(tip - dir * h + side * (s * h * .6f)), 1.006), c, c,
                   1.7f);
    }
    for (auto &n : labels)
        if (front(n.at) && n.size * px * px > 900)
            app.label(v, world(n.at), n.text, IM_COL32(255, 245, 215, 235));

    if (!on || std::abs(time) < 1) { // volcanoes of the last 10 000 years
        float s = 3.2f / px;
        for (auto &q : data->volcanoes) {
            if (!front(q)) continue;
            vec3 east = glm::normalize(vec3(-q.y, q.x, 1e-6f)), north = glm::cross(q, east);
            vec4 c(1.3f, .42f, .08f, .9f);
            r.line(at(q - (east + north) * s), at(q + north * s), c, c, 1.6f);
            r.line(at(q + north * s), at(q + (east - north) * s), c, c, 1.6f);
        }
    }
    if (!on) // earthquakes since 1900. Deep earthquakes are in the sinking plates, far from the trench
        for (auto &q : data->quakes) {
            if (q.jd > jd) break;
            if (!front(q.at)) continue;
            vec3 c = q.depth < 70    ? vec3(1, .30f, .14f)
                     : q.depth < 300 ? vec3(1, .85f, .2f)
                                     : vec3(.35f, .6f, 1);
            float seconds = float((jd - q.jd) / std::max(daysPerSecond, .02)), strong = q.size - 6;
            r.points.push_back({at(q.at), 2.5f + strong * 1.6f, vec4(c, .35f)});
            if (seconds > 2.5f) continue;
            float f = seconds / 2.5f,
                  size = (.02f + .05f * strong) * (.15f + f); // a wave that becomes larger
            vec3 east = glm::normalize(vec3(-q.at.y, q.at.x, 1e-6f)), north = glm::cross(q.at, east), last;
            for (int i = 0; i <= 28; ++i) {
                float a = i * float(k::pi) / 14;
                vec3 p = glm::normalize(q.at + (east * std::cos(a) + north * std::sin(a)) * size);
                if (i) r.line(at(last), at(p), vec4(c * 1.6f, 1 - f), vec4(c * 1.6f, 1 - f), 2.6f);
                last = p;
            }
            r.points.push_back({at(q.at), 26 * (1 - f) + 6, vec4(c, 1.6f * (1 - f))});
            if (q.size >= 7.5f) {
                char b[48];
                snprintf(b, 48, "M %.1f", q.size);
                app.label(v, world(q.at), b, IM_COL32(255, 200, 170, 255));
            }
        }

    if (!follow || !on || !earth()) return;
    // The way of one city through the complete time
    int spot = follow - 1;
    if (trailSpot != spot || trailEnd < film.ready() - 20 || (trailEnd < film.ready() && !late())) {
        trailSpot = spot;
        trailEnd = film.ready();
        trail.clear();
        for (double t = -1000; t <= trailEnd; t += 5) {
            vec3 p;
            trail.push_back(placeAt(spot, t, p) ? p : vec3(0)); // (0, 0, 0) = the crust does not exist
        }
    }
    for (size_t i = 1; i < trail.size(); ++i) {
        vec3 a = trail[i - 1], b = trail[i];
        if (a == vec3(0) || b == vec3(0) || !front(a) || !front(b)) continue;
        bool past = -1000 + 5. * double(i) <= time;
        vec4 c = past ? vec4(1.2f, 1, .45f, .9f) : vec4(1, .9f, .6f, .28f);
        r.line(at(a, 1.008), at(b, 1.008), c, c, past ? 2.6f : 1.6f);
    }
    vec3 p;
    if (placeAt(spot, shown(), p) && front(p)) {
        r.points.push_back({at(p, 1.01), 22, {1.6f, 1.3f, .5f, 1}});
        app.label(v, world(p), data->spots[spot].name, IM_COL32(255, 235, 140, 255));
    }
}

// ---------------------------------------------------------------- menu
bool Tectonics::hasPanel(const std::string &name) const { return worldOf(name) != nullptr; }

// The part "Plate tectonics" of the menu.
bool Tectonics::panel(const std::string &name, const mat3 &rotation) {
    ui::title(app, "Plate tectonics");
    if (!ready()) {
        ui::note(data ? "The plate data are not complete. Run: python tools/fetch_data.py tectonics"
                      : "The program reads the plate data...");
        return false;
    }
    const bool home = name == "Earth", mine = on && body == name;
    bool changed = false;
    if (mine && ImGui::Button("Back to the calendar", {-1, 0})) {
        on = false;
        return true;
    }
    if (home)
        panelEarth(mine, rotation, changed);
    else
        panelOther(*worldOf(name), mine, rotation, changed);
    if (!mine) return changed;

    // The force model
    double t = shown();
    ui::title(app, home ? "Future: force model" : "Force model");
    auto [a, b] = film.around(std::max(t, 0.));
    if (a && (t > 0 || !home)) {
        int count = 0;
        for (auto &p : a->plates) count += p.cover > .0005f;
        ui::row("Plates", "%d", count);
        ui::row("Mean speed", "%.0f mm per year", a->speed);
        // The first frame has no value, because no time has passed yet
        ui::row("New sea floor", "%.1f km\u00b2 per year", a->time > 0 ? a->created : b->created);
        if (home) {
            ui::row("Dry land", "%.0f %% of the globe", a->dry * 100);
            ui::row("Highest area", "%.0f m", a->highest);
        }
    }
    bool again = false; // the user changed a value: calculate the film again
    ui::slide("Weight of the sinking plates (1 = real)", &pull, .3, 3, "%.2f");
    again |= ImGui::IsItemDeactivatedAfterEdit();
    ui::slide("Stiffness of the mantle (1 = real)", &drag, .3, 5, "%.2f", true);
    again |= ImGui::IsItemDeactivatedAfterEdit();
    again |= ImGui::Checkbox("Plates can break and join", &changes);
    if (ImGui::Button("Another future", {-1, 0})) {
        ++seed;
        again = true;
    }
    ImGui::SetItemTooltip(
        "Small events decide where a plate breaks. This button uses different small events.");
    if (again) startFilm();
    if (t > 0) { // the last events
        auto story = film.events();
        int shownEvents = 0;
        for (size_t i = story.size(); i-- > 0 && shownEvents < 5;)
            if (story[i].time <= t) {
                ImGui::TextDisabled("+%.0f", story[i].time);
                ImGui::SameLine(44 * ui::unit());
                ImGui::TextWrapped("%s", story[i].text.c_str());
                ++shownEvents;
            }
    } else if (home)
        ui::note("Move the time slider past today to see the calculated future.");
    return changed;
}

// The part of the menu for the Earth: clock, key moments and pictures.
void Tectonics::panelEarth(bool mine, const mat3 &rotation, bool &changed) {
    auto begin = [&](int number) {
        if (!on) {
            open("Earth", rotation);
            app.ov.plates = changed = true;
        }
        moment(number);
    };
    if (!mine) {
        ui::note(
            "The shell of the Earth has 52 plates. They move 10 to 100 mm each year, as fast as "
            "fingernails or hair grow. The geological clock goes 1000 million years back and 250 million "
            "years into the future.");
        if (ImGui::Button("Start the geological clock", {-1, 0})) begin(5);
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##Go to a time", "Go to a time (million years)")) {
        for (int i = 0; i < moments(); ++i) {
            char b[96];
            snprintf(b, 96, "%+.0f  %s", momentList[i].time, momentList[i].name);
            if (ImGui::Selectable(b)) begin(i);
        }
        ImGui::EndCombo();
    }
    if (mine) {
        double t = shown();
        ui::row("Period", "%s", periodName(t));
        const char *text = momentList[0].text;
        for (auto &m : momentList)
            if (m.time <= t + .01) text = m.text;
        ui::note(text);
        // Follow one city through the time
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##Follow a city", follow ? data->spots[follow - 1].name : "Follow a city")) {
            if (ImGui::Selectable("None")) follow = 0;
            for (int i = 0; i < int(data->spots.size()); ++i)
                if (data->spots[i].city && ImGui::Selectable(data->spots[i].name)) follow = i + 1;
            ImGui::EndCombo();
        }
        if (follow) {
            vec3 p, q;
            int spot = follow - 1;
            if (placeAt(spot, t, p)) {
                double lat = lonLat(p).y, now = data->spots[spot].lat;
                ui::row("Latitude", "%.0f\u00b0 %s, today %.0f\u00b0 %s", std::abs(lat), lat < 0 ? "S" : "N",
                        std::abs(now), now < 0 ? "S" : "N");
                double other = t - 1 >= tMin() ? t - 1 : t + 1;
                if (placeAt(spot, other, q)) ui::row("Speed", "%.0f mm per year", glm::distance(p, q) * 6371);
            } else
                ui::note("The ground below this city does not exist at this time.");
        }
    }
    ImGui::Checkbox("Plate colours", &app.ov.plateColours);
    ImGui::SameLine();
    ImGui::Checkbox("Age of the sea floor", &app.ov.seaFloor);
    if (app.ov.seaFloor)
        ui::note(
            "Red = new, yellow = 45, green = 75, blue = 180 million years old. Grey = this sea floor sank "
            "into the mantle, thus nobody knows its age.");
    if (mine)
        ImGui::Checkbox("Light from the side of the camera", &sideLight);
    else {
        if (ImGui::Checkbox("Hold the globe still", &still) && still) axes = upright(rotation);
        ImGui::SetItemTooltip(
            "The calendar continues, but the globe does not turn. Use this for a high speed.");
        if (ImGui::Button("Earthquakes from 2004 to 2012", {-1, 0})) {
            wantDate = 2453360; // six days before the earthquake of Sumatra, magnitude 9.1
            wantRate = 6;
            still = app.ov.plates = true;
            axes = upright(rotation);
            lookAt = vec3(onGlobe(115, 5));
        }
    }
}

// The part of the menu for the other rocky worlds: can their plates move?
void Tectonics::panelOther(const World &w, bool mine, const mat3 &rotation, bool &changed) {
    if (menuBody != w.name) {
        menuBody = w.name;
        heat = 1;
        water = w.water;
    }
    PlateBudget b = plateBudget(w.heat * heat, w.surface, w.mantle, w.depth, w.gravity, water);
    ui::row("Heat from inside", "%.0f mW/m\u00b2", w.heat * heat * 1000);
    ui::row("Shell thickness", "%.0f km", b.plateThickness);
    ui::row("Pull / friction", "%.2f", b.ratio);
    ui::note(b.ratio > 1
                 ? "The pull of a sinking plate is larger than the friction. Thus plates can move."
                 : "The shell is too thick or too dry. The friction is larger than the pull, thus the "
                   "shell stays in one piece. Add heat or water to change this.");
    ui::slide("Heat from the inside (1 = real)", &heat, 1, 15, "%.1f", true);
    ui::slide("Water in the rock (1 = Earth)", &water, 0, 1, "%.2f");
    ImGui::BeginDisabled(b.ratio <= 1);
    if (ImGui::Button(mine ? "Start again" : "Start the plates", {-1, 0})) {
        filmBody.clear(); // calculate a new film
        open(w.name, rotation);
        time = 0;
        app.ov.plates = changed = true;
    }
    ImGui::EndDisabled();
    ImGui::Checkbox("Plate colours", &app.ov.plateColours);
    if (mine) ImGui::Checkbox("Light from the side of the camera", &sideLight);
}
} // namespace qc
