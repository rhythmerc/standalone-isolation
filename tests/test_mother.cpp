#include "mother/model.h"
#include "../tools/recomp/runtime/muthr.h"
#include "viewer/mother.h"

#include "test_framework.h"

#include <set>
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

using namespace iso;
using V = Mother::V;

namespace {

constexpr float kDt = 1 / 36.0f;
const V kEyes{-24.1f, 9.18f, 6.9f}, kBody{-24.1f, 7.61f, 6.9f}; // someone beside her chair

// Her console as the viewer drives it.
struct Room {
    Mother m;
    std::vector<uint8_t> film;
    explicit Room(const std::filesystem::path& folder = {}) : m(folder) { m.monitor(true); }
    uint32_t step(uint32_t held, const V& eyes, const V& body, bool may = true) {
        m.buttons(held, true), m.frame(kDt, may, eyes, body), m.shows(kDt, film);
        return held;
    }
    void sit() {
        step(0, kEyes, kBody), step(1, kEyes, kBody);
        for (int i = 0; i < 100 && !m.sits(); i++) step(0, kEyes, Mother::feet());
    }
    int waits(int most) { // for her, whose mind has a thread of its own
        int n = 0;
        for (; n < most && m.talk().busy(); n++) step(0, kEyes, Mother::feet()), std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return n;
    }
    void ask(const char* question) {
        for (const char* c = question; *c; c++) m.press(*c);
        m.press(Mother::kEnter);
    }
    bool says(const char* text) const { return m.talk().text().find(text) != std::string::npos; }
};

const char* const kCards = "== SHIP | ship, torrens\n? how big is the ship / how long is the ship\nS The Torrens is about 300 meters long.\nS The port of the Torrens is Saint Clair.\n"
                           "== CREW | crew, captain, verlaine\n? who is the captain\nS The captain is Diane Verlaine.\n? open *\n= Doors are not controlled from this console.\nS! Special order 937 is classified.\n";
std::filesystem::path folder(const char* name) {
    const std::filesystem::path at = gt3r::test::temp_dir(name);
    std::ofstream(at / "cards.txt", std::ios::binary) << kCards;
    return at;
}

} // namespace

TEST(mother_sits_down_and_gets_up) {
    Room r;
    r.m.monitor(false);
    CHECK(r.step(1, kEyes, kBody) == 1 && !r.m.on()); // no monitor: A is the game's
    r.m.monitor(true);
    r.step(0, {-20, 9.18f, 3}, kBody);
    CHECK(!r.m.offers());
    r.step(0, kEyes, kBody, false);
    CHECK(!r.m.offers());
    r.step(0, kEyes, kBody);
    CHECK(r.m.offers());
    uint32_t held = 1 | 1 << 6;
    r.m.buttons(held, true);
    CHECK(held == 1u << 6); // A is hers, the menu is not
    int turns = 0;
    float least = 1;
    for (int i = 0; i < 100 && !r.m.sits(); i++) r.step(1, kEyes, r.m.on() ? Mother::feet() : kBody), turns += r.m.turns(), least = std::min(least, r.m.light());
    CHECK(r.m.sits() && turns == 1 && least == 0);
    CHECK(gt3r::render::length(r.m.leads() - Mother::seat()) == 0);
    for (int i = 0; i < 100 && r.m.on(); i++) r.step(2, kEyes, r.m.light() == 0 ? kBody : Mother::feet());
    CHECK(!r.m.on() && r.m.talk().text().empty());
    held = 2;
    r.m.buttons(held, true);
    CHECK(held == 0); // (B stays hers until it is let go of)
}

TEST(mother_comes_up_once_someone_sits) {
    Room r;
    r.step(0, kEyes, kBody);
    CHECK(r.m.talk().text().empty());
    r.sit();
    CHECK(r.m.talk().busy() && !r.says("INQUIRY"));
    const int took = r.waits(200);
    CHECK(took > 40 && took < 60 && r.says("INTERFACE READY FOR INQUIRY\n\n> "));
    // Who types does not wait for it; what is no key of hers changes nothing.
    Room q;
    q.sit();
    CHECK(!q.m.press(27) && q.m.talk().boots());
    CHECK(q.m.press('h') && !q.m.talk().boots() && q.m.talk().line() == "H" && q.says("INQUIRY\n\n> H"));
}

TEST(mother_keys_by_a_ray) {
    using namespace gt3r::render;
    Room r;
    r.sit(), r.waits(200);
    const Mother::Board at = Mother::board();
    int h = 0;
    for (const Mother::Key& k : Mother::keys()) {
        const V to = at.middle + at.right * (((float(k.column) + float(k.wide) / 2) / Mother::kColumns - 0.5f) * Mother::kWidth) + at.up * ((0.5f - (float(k.row) + 0.5f) / Mother::kRows) * Mother::kWidth * Mother::kHigh / Mother::kWide);
        const V from = Mother::seat() + V{h ? 0.1f : -0.1f, -0.25f, h ? -0.1f : 0.1f};
        const auto points = [&](float trigger) { return r.m.hand(h, true, from, normalize(to - from), trigger, at); };
        CHECK(!points(0).pressed);
        const Mother::Ray is = points(1);
        CHECK(is.is && is.key >= 0 && !std::strcmp(Mother::keys()[size_t(is.key)].name, k.name));
        if (std::strlen(k.name) == 1) CHECK(is.pressed);
        CHECK(!points(1).pressed); // held, it is one stroke
        points(0);
        if (std::strlen(k.name) == 1) CHECK(r.m.talk().line() == k.name);
        r.m.press(Mother::kClear), h ^= 1;
    }
    CHECK(!r.m.hand(0, true, Mother::seat(), {0, 1, 0}, 1, at).is);
}

TEST(mother_answers_from_her_cards) {
    Room r(folder("mother-cards"));
    r.sit(), r.waits(400);
    for (const auto& [question, answer] : {std::pair{"how long is the torrens", "300 METERS LONG"}, {"who is the captain", "DIANE VERLAINE"}, {"open the door", "NOT CONTROLLED FROM THIS"}, {"what time is it", "THE TIME IS "}}) {
        r.m.press(Mother::kClear);
        r.ask(question);
        CHECK(r.m.talk().busy());
        r.m.press('x');
        CHECK(r.m.talk().line().empty()); // (she thinks: nothing goes in)
        r.waits(2000);
        std::string said;
        std::stringstream all(r.m.talk().text());
        for (std::string word; all >> word;) said += word + " "; // (as it reads: a long line goes on in the next)
        CHECK(said.find(answer) != std::string::npos);
    }
    for (const std::string& l : MotherTalk::wrapped(r.m.talk().text())) CHECK(l.size() <= size_t(MUTHR_COLUMNS));
    // Gone in the middle of a question: whoever sits down next does not hear of it.
    r.ask("who is the captain"), r.step(0, kEyes, Mother::feet());
    r.m.leave_at_once(), r.sit(), r.waits(400);
    CHECK(!r.says("VERLAINE") && !r.m.talk().busy());
}

TEST(mother_knows_who_he_and_she_are) {
    std::istringstream in("@ he kane, thomas / connor\n@ she verlaine, diane / ellen ripley, ellen, my mother\n== CREW | crew, verlaine, connor\n? who is the captain\nS The captain is Diane Verlaine.\n"
                          "? how old is verlaine\nS Verlaine is 48 years old.\n? how old is connor\nS Connor is 34 years old.\n? how did kane die\nS Kane is missing.\n? is my mother alive\nS Ellen Ripley is missing.\n");
    Cards cards;
    CHECK(cards.read(in));
    const auto says = [&](const char* question, const char* answer) { return cards.answer(question, [](const auto&, const auto&) { return std::nullopt; }) == answer; };
    CHECK(says("who is the captain", "The captain is Diane Verlaine.") && says("how old is she", "Verlaine is 48 years old.")); // (whom she named herself)
    CHECK(says("how old is connor", "Connor is 34 years old.") && says("how old is she", "Verlaine is 48 years old.") && says("how old is he", "Connor is 34 years old.")); // (each for himself)
    CHECK(says("how did kane die", "Kane is missing.") && says("and how did he die", "Kane is missing."));
    CHECK(says("is ellen alive", "Ellen Ripley is missing.") && says("is she alive", "Ellen Ripley is missing.")); // (by any of her names)
    // Nothing but what is asked of someone: of whom the last answer was about.
    CHECK(says("how old is connor", "Connor is 34 years old.") && says("how did kane die", "Kane is missing.") && !says("how old?", "Connor is 34 years old."));
    CHECK(says("who is the captain", "The captain is Diane Verlaine.") && says("how old?", "Verlaine is 48 years old.") && says("how ild", "Verlaine is 48 years old."));
    cards.forget();
    CHECK(!says("how did he die", "Connor is 34 years old."));
}

TEST(mother_lets_the_model_choose) {
    Cards cards;
    std::istringstream in("== TORRENS | torrens ship\n? how long is the torrens\n~ what size is this vessel\nS The Torrens is about 300 meters long.\nS The Torrens is nineteen years old.\nS No accident of the Torrens is on record.\n"
                          "== CREW | crew\nS There is no doctor aboard.\nS! The payment is restricted.\n");
    CHECK(cards.read(in));
    // Without a model a line of ~ leads nowhere, with one it helps to find its sentence.
    CHECK(!cards.straight("what size is this vessel"));
    cards.learns(nullptr);
    CHECK(!cards.near("what size is the vessel").empty() && cards.near("what size is the vessel")[0].fact->text == "The Torrens is about 300 meters long.");
    CHECK(cards.near("which size", 1).size() == 1 && cards.near("xyzzy").empty());
    using Pick = Cards::Pick;
    const auto says = [&](const char* question, const char* wanted, decltype(Pick::kOpen) is) {
        return cards.answer(question, [&](const std::string&, const std::vector<Cards::Found>& facts) -> std::optional<Pick> {
            for (size_t i = 0; i < facts.size(); i++) if (facts[i].fact->text.starts_with(wanted)) return Pick{int(i), is};
            return Pick{-1, Pick::kOpen};
        });
    };
    CHECK(says("which size has that ship", "The Torrens is about", Pick::kYes) == "The Torrens is about 300 meters long."); // (no yes to what is no such question)
    CHECK(says("is the ship of the torrens kind old", "The Torrens is nineteen", Pick::kYes) == "Affirmative. The Torrens is nineteen years old.");
    CHECK(says("do we have some doctor in our crew", "There is no", Pick::kYes) == "There is no doctor aboard."); // (nor against the sentence)
    CHECK(says("had the ship an accident before", "No accident", Pick::kYes) == "No accident of the Torrens is on record.");
    CHECK(says("do we have some doctor in our crew", "There is no", Pick::kNo) == "Negative. There is no doctor aboard.");
    CHECK(!cards.falters());
    CHECK(says("how high is that payment", "The payment", Pick::kOpen).starts_with("Unable to clarify"));
    CHECK(cards.falters() && says("how high is that payment", "The payment", Pick::kOpen).starts_with("Access denied") && cards.falters()); // (she takes her time over it)
    CHECK(says("clarify", "", Pick::kOpen).starts_with("No further enhancement") && cards.falters());
    for (int i = 0; i < 8; i++) CHECK(!says("which size has that ship", "nothing", Pick::kOpen).starts_with("Unable to clarify") && !cards.falters()); // that is for what she must not say
    CHECK(says("which size has that ship", "nothing", Pick::kOpen) != "The Torrens is about 300 meters long.");
    // More questions from their own file, each under its sentence: what is under none that she has is left out. They find it, and lead nowhere by themselves.
    CHECK(cards.near("is a surgeon around").empty());
    std::istringstream more("# more\nThere is no doctor aboard.\n~ is a surgeon around / who treats the wounded\nNothing of hers.\n~ is a pilot around\n");
    cards.more(more), cards.learns([](const std::string& word) { return std::vector<float>{word.starts_with("s") ? 1.0f : 0.0f, word.starts_with("s") ? 0.0f : 1.0f}; });
    const auto found = cards.near("the surgeon");
    CHECK(!found.empty() && found[0].fact->text == "There is no doctor aboard." && !found[0].asked.empty() && found[0].asked[0] == "is a surgeon around");
    CHECK(!cards.straight("is a surgeon around"));
}

TEST(mother_sees_through_mistyped_words) {
    iso::Spelling s;
    s.counts("How old is the Torrens / who is the captain / when do we arrive / is she alive");
    CHECK(s.better("hwo old si the torens") == "hwo old si the torens"); // (she does not know the language yet)
    s.knows({{"how", 90}, {"who", 60}, {"is", 90}, {"the", 90}, {"when", 40}, {"do", 50}, {"we", 50}, {"old", 20}, {"captain", 9}, {"painting", 0}, {"wo", 0}, {"##ing", 5}});
    CHECK(s.better("how old is the torrens?") == "how old is the torrens?");
    CHECK(s.better("hwo old si the torens") == "how old is the torrens"); // the wrong order, one too few
    CHECK(s.better("who is the captaim") == "who is the captain" && s.better("who is the vaptain") == "who is the captain"); // the key beside it
    CHECK(s.better("when do we arrrive") == "when do we arrive" && s.better("is she alibe") == "is she alive");
    CHECK(s.better("hi") == "hi" && s.better("where is the gold") == "where is the gold" && s.better("i've won") == "i've won" && s.better("won't we") == "won't we"); // short, and right as it is
    CHECK(s.better("whois the captain") == "who is the captain" && s.better("who is the cap tain") == "who is the captain"); // spaces
    CHECK(s.better("who is the painting") == "who is the painting" && s.better("who is xyzzy 937") == "who is xyzzy 937"); // what is a word, and what is like none
}

TEST(mother_reads_words_in_pieces) {
    const std::filesystem::path at = std::filesystem::temp_directory_path() / "iso_mother_words";
    std::filesystem::create_directories(at);
    {
        std::ofstream out(at / "words.bin", std::ios::binary);
        const auto number = [&out](uint32_t x) { out.write(reinterpret_cast<const char*>(&x), 4); };
        const auto word = [&out](const std::string& w) { out.put(char(w.size())), out << w; };
        const std::vector<std::string> all{"[PAD]", "the", "torrens", "tor", "##ren", "##s", "?", "300", "'"};
        number(0x3157544d), number(uint32_t(all.size())), number(1);
        for (const std::string& w : all) word(w);
        word("the"), number(7);
    }
    {
        const iso::Words words(at / "words.bin");
        CHECK(words.numbers("the torrens?") == (std::vector<int>{1, 2, 6}));
        CHECK(words.numbers(" tors torren's ") == (std::vector<int>{3, 5, 3, 4, 8, 100})); // (nothing begins with that s: a word it cannot read)
        CHECK(words.known().at("the") == 7 && words.known().at("tor") == 0 && !words.known().contains("##s") && !words.known().contains("[PAD]"));
    }
    const auto refuses = [&at] { try { const iso::Model model(at / "words.bin"); } catch (const std::exception&) { return true; } return false; };
    CHECK(refuses()); // that is no model
    std::filesystem::remove_all(at);
}

TEST(mother_has_a_sentence_for_all_of_her_questions) {
    const std::filesystem::path at = std::filesystem::path(__FILE__).parent_path() / "../src/mother";
    std::ifstream in(at / "cards.txt", std::ios::binary), more(at / "questions.txt", std::ios::binary);
    if (!in || !more) SKIP("the sources are not here");
    std::set<std::string> sentences;
    for (std::string line; std::getline(in, line);) if (const size_t text = line.find(' '); text != line.npos) sentences.insert(line.substr(text + 1));
    int count = 0, lost = 0;
    for (std::string line; std::getline(more, line);) {
        if (line.empty() || line[0] == '#' || line.starts_with("~ ")) continue;
        if (count++; !sentences.contains(line)) lost++, std::printf("  no card says \"%s\"\n", line.c_str());
    }
    CHECK(count > 100 && lost == 0);
}

TEST(mother_finds_every_question_of_her_own_cards) {
    std::ifstream in(std::filesystem::path(__FILE__).parent_path() / "../src/mother/cards.txt", std::ios::binary);
    if (!in) SKIP("the sources are not here");
    std::stringstream all;
    all << in.rdbuf();
    Cards cards;
    CHECK(cards.read(all));
    all.clear(), all.seekg(0);
    std::vector<std::string> asked;
    int questions = 0, wrong = 0;
    for (std::string line; std::getline(all, line);) {
        if (line.starts_with("? ")) {
            for (size_t from = 2, to; from < line.size(); from = to + 3) {
                to = std::min(line.find(" / ", from), line.size());
                if (const std::string q = line.substr(from, to - from); q.find('*') == q.npos) asked.push_back(q);
            }
        } else if (!asked.empty() && !line.empty() && !line.starts_with("~ ")) {
            const size_t text = line.find(' ') + 1;
            for (const std::string& q : asked) {
                const Cards::Fact* is = cards.straight(q);
                questions++;
                if (!is || is->text != line.substr(text)) wrong++, std::printf("  \"%s\" does not lead to its sentence\n", q.c_str());
            }
            asked.clear();
        }
    }
    CHECK(questions > 400 && wrong == 0);
}

TEST(mother_fetches_someone_from_afar) {
    using namespace gt3r::render;
    Room r;
    const V eyes{23.1f, 9.22f, 8.94f};
    V body{23.1f, 7.62f, 8.94f};
    const auto fetched = [&](float each) { // the game takes her there by so many metres a step
        r.step(0, eyes, body), r.m.fetch(eyes, body);
        bool was = false;
        int n = 0;
        for (; n < 900 && !(was && !r.m.on()); n++) {
            if (r.m.on()) {
                const V to = r.m.stands() - body;
                body = length(to) > each ? body + to * (each / length(to)) : r.m.stands();
                was = true;
                CHECK(r.m.light() == 0);
            }
            r.step(0, eyes, body);
        }
        return float(n) * kDt;
    };
    const float took = fetched(0.3f);
    CHECK(took > 4 && took < 5 && length(body - Mother::beside()) < 0.06f);
    // Held up on the way, she is let go of before long.
    body = {5, 7.62f, 0};
    CHECK(fetched(0) < 1.6f);
}

TEST(mother_knows_who_is_in_her_room) {
    Room r;
    const V way{-26.07f, 9.2f, 4.75f}, door{-25.09f, 9.2f, 5.73f}, in{-24.83f, 9.2f, 6.02f};
    const auto is = [&](const V& at) { r.step(0, at, at - V{0, 1.6f, 0}); return r.m.entered(); };
    CHECK(!is(way) && !is(door) && is(in) && is(door) && !is(way)); // (from outside her door is not yet in, from inside it is still)
    CHECK(!is(in - V{0, 4, 0}) && is(in)); // another deck
}

TEST(mother_is_heard) {
    // Sounds of one value each, so that what is heard tells which it is.
    const std::filesystem::path at = folder("mother-sound");
    const auto write = [&](const std::vector<std::pair<uint32_t, int16_t>>& sounds, uint32_t small, uint32_t large) {
        std::ofstream out(at / "keys.bin", std::ios::binary);
        const auto put = [&](const auto& x) { out.write(reinterpret_cast<const char*>(&x), sizeof x); };
        put(0x3359454Bu), put(small), put(large);
        for (const auto& s : sounds) put(s.first);
        for (const auto& s : sounds) for (uint32_t i = 0; i < s.first; i++) put(s.second);
    };
    write({{480, 3277}, {480, 6554}, {4800, 9830}, {4800, 13107}, {960, 16384}}, 1, 1);
    MotherSound s(at);
    std::vector<float> two(48000 * 2);
    const auto heard = [&](int from, int frames) { s.mix(two.data(), frames); return two[size_t(from) * 2]; };
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.02f; };
    CHECK(heard(0, 480) == 0);
    s.enters();
    CHECK(near(heard(100, 4800), 0.3f) && heard(0, 480) == 0); // once
    s.key(false);
    CHECK(near(heard(10, 480), 0.1f));
    s.boots(true);
    CHECK(near(heard(100, 4800), 0.4f) && heard(0, 480) == 0);
    s.prints(true);
    CHECK(near(heard(4000, 4800), 0.5f) && near(heard(4000, 4800), 0.5f)); // round and round, until told
    s.prints(false);
    CHECK(heard(4700, 4800) == 0);
    // A file that is not whole: silence.
    write({{480, 3277}}, 1, 1);
    MotherSound none(at);
    none.enters(), none.key(true), none.mix(two.data(), 480);
    CHECK(two[200] == 0);
}

TEST(mother_room_gets_its_power) {
    // A script's data: the door's two values among others, and one that is on already.
    std::vector<uint32_t> w = {7, 0x00B8AEBB, 0x1B5A724E, 0x785D0DB6, 0xF9D5B9D1, 0, 0x00B8AEBB, 0x1B5A724E, 0x785D0DB6, 0x476D6600, 0, 0x00B8AEBB, 0x1B5A724E, 0x785D0DB6, 0x476D6600, 1, 0x00B8AEBB, 1, 2, 3, 0};
    const std::vector<uint32_t> before = w;
    CHECK(muthr_script(reinterpret_cast<uint8_t*>(w.data()), w.size() * 4) == 2);
    CHECK(w[5] == 1 && w[10] == 1);
    w[5] = w[10] = 0;
    CHECK(w == before);
}
