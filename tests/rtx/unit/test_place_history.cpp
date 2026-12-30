#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "../../../src/frontends/translator/instance_matcher.h"
#include "../../../src/frontends/translator/place_history.h"
#include "../../../src/util/log/log.h"

namespace dxvk {
  Logger Logger::s_instance("test_place_history.log");
}

namespace {
  void require(bool condition, const char* message) {
    if (!condition) {
      throw std::runtime_error(message);
    }
  }

  // One frame of the draws of one mesh, as the D3D9 frontend asks for their objects. Returns each draw's object.
  std::vector<XXH64_hash_t> matchCopies(dxvk::translator::InstanceMatcher& matcher, uint32_t frame, const std::vector<dxvk::Vector3>& places) {
    using namespace dxvk;
    const Vector3 eye(0.f, 0.f, 0.f);
    std::vector<XXH64_hash_t> keys;
    for (const Vector3& place : places) {
      translator::InstanceMatcher::Query query;
      query.material = 7;
      query.uniqueDistanceSqr = 300.f * 300.f;
      query.staleDistanceSqr = query.uniqueDistanceSqr;
      query.reach = translator::startReach(place, eye);
      keys.push_back(matcher.match(1, place, 5, query, frame));
    }
    matcher.endFrame();
    return keys;
  }

  void testCopiesKeepTheirObjects() {
    using namespace dxvk;
    const Vector3 a(40.f, 0.f, 10.f);
    const Vector3 b(64.f, 0.f, 10.f);
    const Vector3 c(88.f, 0.f, 10.f);
    const Vector3 d(52.f, 0.f, 30.f);
    translator::InstanceMatcher matcher;
    matchCopies(matcher, 1, { a, b, c });
    const std::vector<XXH64_hash_t> all = matchCopies(matcher, 2, { a, b, c });
    require(all[0] != all[1] && all[1] != all[2] && all[0] != all[2], "Three copies shared an object.");
    const std::vector<XXH64_hash_t> without = matchCopies(matcher, 3, { b, c });
    require(without[0] == all[1] && without[1] == all[2], "A copy took the object of the one that left the view.");
    // A new copy drawn first must not take the object of a copy that stood still.
    const std::vector<XXH64_hash_t> added = matchCopies(matcher, 4, { d, b, c });
    require(added[1] == all[1] && added[2] == all[2], "A copy that came into view took a still copy's object.");
    require(added[0] != all[0] && added[0] != all[1] && added[0] != all[2], "A new copy got another copy's history.");
    const std::vector<XXH64_hash_t> back = matchCopies(matcher, 5, { a, d, b, c });
    require(back[0] == all[0] && back[1] == added[0] && back[2] == all[1] && back[3] == all[2],
            "A copy that came back did not find its own object.");
  }

  void testMovingCopyAmongStillOnes() {
    using namespace dxvk;
    const Vector3 left(40.f, 0.f, 10.f);
    const Vector3 right(60.f, 0.f, 10.f);
    translator::InstanceMatcher matcher;
    Vector3 car(50.f, 0.f, 0.f);
    matchCopies(matcher, 1, { left, car, right });
    const std::vector<XXH64_hash_t> first = matchCopies(matcher, 2, { left, car, right });
    float step = 0.f;
    for (uint32_t frame = 3; frame < 60; ++frame) {
      // The car speeds up to half a unit a frame and passes between the still copies.
      step = (std::min)(step + 0.05f, 0.5f);
      car.z += step;
      const std::vector<XXH64_hash_t> now = frame % 2 == 0 ? matchCopies(matcher, frame, { left, car, right })
                                                           : matchCopies(matcher, frame, { car, left, right });
      const size_t carIndex = frame % 2 == 0 ? 1 : 0;
      require(now[carIndex] == first[1], "A moving object lost its identity.");
      require(now[1 - carIndex] == first[0] && now[2] == first[2], "A still copy lost its identity to a moving one.");
    }
  }

  // Bushes of one mesh around the player: most are out of view, and the objects of those in view were made last.
  void testCopiesFarFromTheirOccurrence() {
    using namespace dxvk;
    for (const uint32_t count : { 40u, 90u, 400u }) {
      std::vector<Vector3> all;
      for (uint32_t i = 0; i < count; ++i) {
        all.push_back(Vector3(40.f + 24.f * i, 0.f, 10.f));
      }
      translator::InstanceMatcher matcher;
      matchCopies(matcher, 1, all);
      const std::vector<XXH64_hash_t> known = matchCopies(matcher, 2, all);
      const std::vector<Vector3> inView(all.end() - 3, all.end());
      for (uint32_t frame = 3; frame < 9; ++frame) {
        const std::vector<XXH64_hash_t> now = matchCopies(matcher, frame, inView);
        require(std::equal(now.begin(), now.end(), known.end() - 3), "A still copy became a new object because others left the view.");
      }
      if (count > 256) {
        continue;
      }
      // One of them starts to move, while the others stay out of view.
      Vector3 moving = all.back();
      for (uint32_t frame = 9; frame < 20; ++frame) {
        moving.z += 0.2f;
        require(matchCopies(matcher, frame, { moving })[0] == known.back(), "A moving copy became a new object because others left the view.");
      }
    }
  }

  // One draw of a mesh whose still copies the game draws only every few frames.
  XXH64_hash_t matchResting(dxvk::translator::InstanceMatcher& matcher, uint32_t frame, const dxvk::Vector3& place, uint64_t shader = 1,
                            uint64_t material = 7) {
    using namespace dxvk;
    translator::InstanceMatcher::Query query;
    query.material = material;
    query.uniqueDistanceSqr = 300.f * 300.f;
    query.staleDistanceSqr = query.uniqueDistanceSqr;
    query.reach = translator::startReach(place, Vector3(0.f, 0.f, 0.f));
    query.restFrames = 10;
    query.mesh = 99;
    return matcher.match(shader, place, material, query, frame);
  }

  bool allDifferent(std::vector<XXH64_hash_t> keys) {
    std::sort(keys.begin(), keys.end());
    return std::adjacent_find(keys.begin(), keys.end()) == keys.end();
  }

  // The panels of a ceiling, each drawn in one of eight frames, while the camera turns: the light of other lamps gives them
  // another vertex shader, which each gets at its own draw.
  void testRestingCopiesChangeTheirShader() {
    using namespace dxvk;
    constexpr uint32_t kCount = 48;
    std::vector<Vector3> panels;
    for (uint32_t i = 0; i < kCount; ++i) {
      panels.push_back(Vector3(4096.f + 46.f * (i % 8), 2048.f + 46.f * (i / 8), 6400.f));
    }
    translator::InstanceMatcher matcher;
    uint32_t frame = 1;
    for (; frame <= 10; ++frame) {
      for (const Vector3& panel : panels) {
        matchResting(matcher, frame, panel);
      }
      matcher.endFrame();
    }
    for (const uint64_t shader : { 1u, 2u, 3u, 1u }) {
      std::vector<XXH64_hash_t> first(kCount);
      for (uint32_t round = 0; round < 4; ++round) {
        for (uint32_t turn = 0; turn < 8; ++turn, ++frame) {
          for (uint32_t i = turn; i < kCount; i += 8) {
            // The camera's rounding moves the place a little in each round.
            const Vector3 place = panels[i] + Vector3(0.03f, -0.02f, 0.01f) * float(round % 3);
            const XXH64_hash_t key = matchResting(matcher, frame, place, shader);
            require(round == 0 || key == first[i], "A resting copy lost its object after a change of its shader.");
            first[i] = key;
          }
          matcher.endFrame();
        }
      }
      require(allDifferent(first), "Resting copies shared an object after a change of their shader.");
    }
  }

  void testRestingCopyChangesItsMaterial() {
    using namespace dxvk;
    const Vector3 a(400.f, 0.f, 10.f);
    const Vector3 b(404.f, 0.f, 10.f);
    translator::InstanceMatcher matcher;
    std::vector<XXH64_hash_t> known(2);
    for (uint32_t frame = 1; frame < 4; ++frame) {
      known = { matchResting(matcher, frame, a), matchResting(matcher, frame, b) };
      matcher.endFrame();
    }
    require(matchResting(matcher, 8, b, 1, 8) == known[1], "A resting copy became a new object with its material.");
    matcher.endFrame();
    require(matchResting(matcher, 9, a) == known[0], "A resting copy lost its object to one with another material.");
  }

  // A moving object that is drawn in two passes, each with its own shader, keeps the object of each pass.
  void testMovingPassesAmongRestingCopies() {
    using namespace dxvk;
    translator::InstanceMatcher matcher;
    const Vector3 still(300.f, 0.f, 40.f);
    Vector3 door(300.f, 0.f, 0.f);
    std::vector<XXH64_hash_t> known;
    for (uint32_t frame = 1; frame < 60; ++frame) {
      door.x += frame > 5 ? 1.5f : 0.f;
      const std::vector<XXH64_hash_t> now { matchResting(matcher, frame, door, 1), matchResting(matcher, frame, door, 2) };
      if (frame < 5 || frame % 8 == 0) {
        matchResting(matcher, frame, still, 1);
      }
      matcher.endFrame();
      require(frame < 3 || now == known, "A pass of a moving object became a new object.");
      known = now;
    }
  }

  // One draw of a mesh whose copies have one pivot. angle turns the copy about it.
  XXH64_hash_t matchTurned(dxvk::translator::InstanceMatcher& matcher, uint32_t frame, float angle, uint32_t restFrames = 10,
                           XXH64_hash_t group = 1) {
    using namespace dxvk;
    const Vector3 pivot(804.f, 2828.f, 7004.f);
    translator::InstanceMatcher::Query query;
    query.material = 7;
    query.uniqueDistanceSqr = 300.f * 300.f;
    query.staleDistanceSqr = query.uniqueDistanceSqr;
    query.reach = translator::startReach(pivot, pivot + Vector3(400.f, 0.f, 0.f));
    query.restFrames = restFrames;
    query.mesh = 3;
    query.axes[0] = Vector3(std::cos(angle), std::sin(angle), 0.f);
    query.axes[1] = Vector3(-std::sin(angle), std::cos(angle), 0.f);
    query.axes[2] = Vector3(0.f, 0.f, 1.f);
    return matcher.match(group, pivot, 5, query, frame);
  }

  // The four parts of a round railing are one mesh about one pivot, and each part is drawn in one of eight frames.
  void testRestingCopiesAboutOnePivot() {
    using namespace dxvk;
    constexpr float kQuarter = 1.5707963f;
    translator::InstanceMatcher matcher;
    std::vector<XXH64_hash_t> known(4);
    uint32_t frame = 1;
    for (; frame <= 10; ++frame) {
      for (uint32_t i = 0; i < 4; ++i) {
        known[i] = matchTurned(matcher, frame, kQuarter * i);
      }
      matcher.endFrame();
    }
    require(allDifferent(known), "Copies about one pivot shared an object.");
    for (; frame < 80; ++frame) {
      for (uint32_t i = 0; i < 4; ++i) {
        if (frame % 8 == 2 * i) {
          require(matchTurned(matcher, frame, kQuarter * i + 1e-5f * (frame % 3)) == known[i],
                  "A resting copy took the object of another one about its pivot.");
        }
      }
      matcher.endFrame();
    }
    // A fifth copy that comes into view gets an object of its own.
    const XXH64_hash_t added = matchTurned(matcher, frame, kQuarter * 0.5f);
    require(std::find(known.begin(), known.end(), added) == known.end(), "A copy that came into view took a resting one's object.");
  }

  // The camera turns, and the game draws every copy with another shader, one copy after another in neighbouring frames.
  void testCopiesAboutOnePivotUnderNewKeys() {
    using namespace dxvk;
    constexpr float kFull = 6.2831853f;
    for (const uint32_t copies : { 4u, 8u }) {
      translator::InstanceMatcher matcher;
      std::vector<XXH64_hash_t> known(copies);
      uint32_t frame = 1;
      for (; frame <= 16; ++frame) {
        for (uint32_t i = 0; i < copies; ++i) {
          matchTurned(matcher, frame, kFull / copies * i, 10, 1);
        }
        matcher.endFrame();
      }
      const uint32_t settled = frame + 8;
      for (; frame < 160; ++frame) {
        const uint32_t i = frame % 8;
        if (i < copies) {
          const XXH64_hash_t now = matchTurned(matcher, frame, kFull / copies * i, 10, 2);
          require(frame < settled || now == known[i], "A copy under a new key took the object of another one about its pivot.");
          known[i] = now;
        }
        matcher.endFrame();
      }
      require(allDifferent(known), "Copies about one pivot shared an object under their new key.");
    }
  }

  // Objects that turn about their pivot keep their object, from rest and at once.
  void testTurningObjects() {
    using namespace dxvk;
    for (const float start : { 0.05f, 0.6f }) {
      translator::InstanceMatcher matcher;
      const bool fromRest = start < 0.1f;
      uint32_t frame = 1;
      XXH64_hash_t known = 0;
      for (; fromRest && frame <= 20; ++frame) {
        known = matchTurned(matcher, frame, 0.f);
        matcher.endFrame();
      }
      frame += fromRest ? 7 : 0;
      float angle = 0.f;
      float step = start;
      for (uint32_t i = 0; i < 40; ++i, ++frame) {
        angle += step;
        step = std::min(step * 1.5f, 0.6f);
        const XXH64_hash_t now = matchTurned(matcher, frame, angle);
        matcher.endFrame();
        require(known == 0 || now == known, "An object that turns became a new object.");
        known = now;
      }
    }
  }

  void testBatchPlaces() {
    using namespace dxvk;
    using Places = std::vector<std::pair<uint32_t, Vector4>>;
    const Vector4 a(40.f, 0.f, 10.f, 1.f);
    const Vector4 b(64.f, 0.f, 10.f, 1.f);
    const Vector4 c(88.f, 0.f, 10.f, 1.f);
    const Vector4 d(99.f, 0.f, 40.f, 1.f);
    const auto follow = [](translator::PlaceHistory& history, const Places& places) {
      translator::PlaceList list;
      list.pPlaces = places.data();
      list.count = places.size();
      return history.follow(list);
    };
    translator::PlaceHistory history;
    require(history.empty(), "A new object had places.");
    follow(history, { { 10, a }, { 11, b }, { 12, c } });
    require(follow(history, { { 10, a }, { 11, b }, { 12, c } }), "An unchanged batch lost its vertex history.");
    // The second tree leaves: the first place is unchanged and every later index holds another tree.
    require(!follow(history, { { 10, a }, { 11, c }, { 12, d } }), "A list that shifts after its first place kept another tree's history.");
    require(follow(history, { { 10, a }, { 11, c }, { 12, d } }), "A batch did not settle on its new list.");
    require(!follow(history, { { 10, a }, { 11, c } }), "A shorter list kept the longer one's history.");
    // An object that moves keeps its vertex history, also while it speeds up.
    Vector4 car(50.f, 0.f, 0.f, 1.f);
    follow(history, { { 10, car } });
    for (float step = 0.1f; step < 8.f; step *= 1.5f) {
      car.x += step;
      require(follow(history, { { 10, car } }), "A moving object's history was dropped.");
    }

    translator::PlaceList one;
    const Places abc { { 10, a }, { 11, b }, { 12, c } };
    const Places acb { { 10, a }, { 11, c }, { 12, b } };
    require(one.key() == 0, "An empty list has a key.");
    one.pPlaces = abc.data();
    one.count = abc.size();
    const uint64_t key = one.key();
    one.pPlaces = acb.data();
    require(key != 0 && one.key() != key, "Two batches of the same trees in another order have one key.");
  }

  void testContinuedPlace() {
    using namespace dxvk;
    translator::PlacedDraw last;
    last.mesh = 11;
    last.centre = Vector3(40.f, 2.f, 10.f);
    last.extent = 6.f;
    translator::PlacedDraw now = last;
    require(translator::continuedDistanceSqr(last, now, false) == 0.f, "A change of the vertex shader in place lost the history.");
    now.centre.x += 24.f;
    require(translator::continuedDistanceSqr(last, now, true) < 0.f, "Another copy of the mesh took over the history.");
    now = last;
    now.mesh = 12;
    require(translator::continuedDistanceSqr(last, now, false) < 0.f, "Another mesh in the same place took over the history.");
    require(translator::continuedDistanceSqr(last, now, true) == 0.f, "The same look from another range of a buffer lost the history.");
    last.places = 21;
    now = last;
    require(translator::continuedDistanceSqr(last, now, false) == 0.f, "A batch with another shader lost the history.");
    now.places = 23;
    require(translator::continuedDistanceSqr(last, now, true) < 0.f, "A batch of other trees took over the history.");
  }

  void testStandsStill() {
    using namespace dxvk;
    const Vector3 minPos(-50.f, -10.f, 0.f);
    const Vector3 maxPos(50.f, 10.f, 200.f);
    Matrix4 place;
    place[3] = Vector4(-70000.f, 20000.f, 8000.f, 1.f);
    Matrix4 rounded = place;
    rounded[3] = Vector4(-70000.3f, 20000.2f, 7999.9f, 1.f);
    require(translator::standsStill(place, rounded, minPos, maxPos), "Rounding far from the origin counted as a move.");
    Matrix4 moved = place;
    moved[3] = Vector4(-70000.f, 20004.f, 8000.f, 1.f);
    require(!translator::standsStill(place, moved, minPos, maxPos), "A move was taken for rounding.");
    Matrix4 turned = place;
    const float angle = 0.05f;
    turned[0] = Vector4(std::cos(angle), std::sin(angle), 0.f, 0.f);
    turned[1] = Vector4(-std::sin(angle), std::cos(angle), 0.f, 0.f);
    require(!translator::standsStill(place, turned, minPos, maxPos), "A door that opens counted as still.");
  }

  void testStartedToMove() {
    using namespace dxvk;
    const uint32_t rest = 10;
    const float reach = 15.f;
    // A pistol, 20 units long.
    const Vector3 minPos(-10.f, -1.f, -3.f);
    const Vector3 maxPos(10.f, 1.f, 3.f);
    Matrix4 hand;
    hand[3] = Vector4(-70000.f, 20000.f, 8000.f, 1.f);
    Matrix4 step = hand;
    step[3] = Vector4(-70009.f, 20003.f, 8004.f, 1.f);
    require(translator::startedToMove(hand, step, minPos, maxPos, reach, 200, 1, rest), "A pistol was left behind by its owner.");
    require(!translator::startedToMove(hand, step, minPos, maxPos, reach, 200, 2, rest),
            "An object left out for two frames was taken for the new one.");
    require(!translator::startedToMove(hand, step, minPos, maxPos, reach, 11, 1, rest),
            "A copy that has just started to take turns was taken for its neighbour.");
    Matrix4 other = hand;
    other[3] = Vector4(-70000.f, 20040.f, 8000.f, 1.f);
    require(!translator::startedToMove(hand, other, minPos, maxPos, reach, 200, 1, rest), "Another person's pistol was taken for it.");
    Matrix4 scaled = hand;
    scaled[0] = Vector4(0.1f, 0.f, 0.f, 0.f);
    scaled[1] = Vector4(0.f, 0.1f, 0.f, 0.f);
    scaled[2] = Vector4(0.f, 0.f, 0.1f, 0.f);
    require(translator::startedToMove(scaled, step, minPos, maxPos, reach, 200, 1, rest), "The trigger was left behind by the pistol.");
    require(!translator::startedToMove(scaled, step, minPos, maxPos, 0.f, 200, 1, rest), "The size of the object in the world was not used.");
  }

  void testViewEye() {
    using namespace dxvk;
    const float c = std::cos(0.7f);
    const float s = std::sin(0.7f);
    Matrix4 viewToWorld;
    viewToWorld[0] = Vector4(c, 0.f, -s, 0.f);
    viewToWorld[2] = Vector4(s, 0.f, c, 0.f);
    viewToWorld[3] = Vector4(12.f, 3.f, -40.f, 1.f);
    const Vector3 eye = translator::viewEye(inverseAffine(viewToWorld));
    require(length(eye - Vector3(12.f, 3.f, -40.f)) < 1e-3f, "The camera's place was not read from its view matrix.");
  }
}

int main() {
  try {
    testCopiesKeepTheirObjects();
    testMovingCopyAmongStillOnes();
    testCopiesFarFromTheirOccurrence();
    testRestingCopiesChangeTheirShader();
    testRestingCopyChangesItsMaterial();
    testMovingPassesAmongRestingCopies();
    testRestingCopiesAboutOnePivot();
    testCopiesAboutOnePivotUnderNewKeys();
    testTurningObjects();
    testBatchPlaces();
    testContinuedPlace();
    testStandsStill();
    testStartedToMove();
    testViewEye();
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return -1;
  }
  std::cout << "All place history tests passed." << std::endl;
  return 0;
}
