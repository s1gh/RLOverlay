// Passive X11/XWayland Present observer. No game hooks or overlay windows.
#include "present_intervals.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <poll.h>
#include <string>
#include <vector>
#include <xcb/present.h>
#include <xcb/xcb.h>

using Clock = std::chrono::steady_clock;
using Windows = std::vector<xcb_window_t>;

static void discover(xcb_connection_t *c, xcb_window_t root, Windows &targets,
                     bool selected = false) {
  if (!selected) {
    auto prop = xcb_get_property(c, 0, root, XCB_ATOM_WM_CLASS,
                                 XCB_GET_PROPERTY_TYPE_ANY, 0, 256);
    auto *reply = xcb_get_property_reply(c, prop, nullptr);
    if (reply) {
      std::string name(static_cast<char *>(xcb_get_property_value(reply)),
                       xcb_get_property_value_length(reply));
      free(reply);
      for (auto &ch : name)
        ch = std::tolower(static_cast<unsigned char>(ch));
      selected = name.contains("rocketleague") ||
                 name.contains("rocket league") ||
                 name.contains("steam_app_252950");
    }
  }
  if (selected)
    targets.push_back(root);
  auto *tree = xcb_query_tree_reply(c, xcb_query_tree(c, root), nullptr);
  if (!tree)
    return;
  auto *children = xcb_query_tree_children(tree);
  for (int i = 0; i < xcb_query_tree_children_length(tree); i++)
    discover(c, children[i], targets, selected);
  free(tree);
}

static int fail(const char *message) {
  fprintf(stderr, "%s\n", message);
  return 2;
}

int main(int argc, char **argv) {
  if (argc < 2 || argc > 3)
    return fail("Usage: rl-present SECONDS [XID]");
  int seconds = atoi(argv[1]);
  if (seconds < 1 || seconds > 3600)
    return fail("Expected 1 to 3600 seconds");
  int screen = 0;
  auto *c = xcb_connect(nullptr, &screen);
  if (xcb_connection_has_error(c))
    return fail("Cannot connect to X11. Check DISPLAY and XWayland access.");
  auto *ext = xcb_get_extension_data(c, &xcb_present_id);
  if (!ext || !ext->present)
    return fail("Present extension unavailable");
  auto *version = xcb_present_query_version_reply(
      c, xcb_present_query_version(c, 1, 0), nullptr);
  if (!version)
    return fail("Present negotiation failed");
  free(version);
  auto roots = xcb_setup_roots_iterator(xcb_get_setup(c));
  while (screen-- > 0)
    xcb_screen_next(&roots);
  Windows targets;
  if (argc == 3)
    discover(c, strtoul(argv[2], nullptr, 0), targets, true);
  else
    discover(c, roots.data->root, targets);
  if (targets.empty())
    return fail("No Rocket League X window found. Start the game under "
                "X11/XWayland or specify --xid.");
  int subscribed = 0;
  for (auto w : targets) {
    auto cookie = xcb_present_select_input_checked(
        c, xcb_generate_id(c), w, XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY);
    auto *error = xcb_request_check(c, cookie);
    if (!error)
      ++subscribed;
    free(error);
  }
  if (!subscribed)
    return fail("Unable to subscribe to game window");
  std::map<xcb_window_t, std::vector<Sample>> streams;
  pollfd fd{xcb_get_file_descriptor(c), POLLIN, 0};
  const auto end = Clock::now() + std::chrono::seconds(seconds);
  while (Clock::now() < end) {
    while (auto *e = xcb_poll_for_event(c)) {
      if (e->response_type == XCB_GE_GENERIC) {
        auto *ev = reinterpret_cast<xcb_present_complete_notify_event_t *>(e);
        if (ev->extension == ext->major_opcode &&
            ev->event_type == XCB_PRESENT_COMPLETE_NOTIFY &&
            ev->kind == XCB_PRESENT_COMPLETE_KIND_PIXMAP) {
          xcb_window_t w = ev->window;
          streams[w].push_back({ev->ust, ev->mode});
        }
      }
      free(e);
    }
    if (xcb_connection_has_error(c))
      return fail("Lost X connection");
    auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                         end - Clock::now())
                         .count();
    if (remaining > 0)
      poll(&fd, 1, int(remaining));
  }
  xcb_disconnect(c);
  if (streams.empty())
    return fail("No pixmap completions. This presentation path may not support "
                "external capture.");
  // Wine may present on a child window. Never interleave separate swapchains.
  auto best =
      std::max_element(streams.begin(), streams.end(), [](auto &a, auto &b) {
        return a.second.size() < b.second.size();
      });
  auto &[window, rows] = *best;
  PresentIntervals stream;
  for (auto row : rows)
    stream.add(row, row.mode == XCB_PRESENT_COMPLETE_MODE_SKIP);
  fprintf(stderr,
          "window=0x%x intervals=%zu skipped=%u shared_ust=%u missing_ust=%u "
          "backwards_ust=%u\n",
          window, stream.intervals.size(), stream.skipped, stream.shared,
          stream.missing, stream.backwards);
  puts("frametime,ust_us,mode,xid,skips,shared_ust,missing_ust,backwards_ust");
  for (auto [row, us] : stream.intervals) {
    printf("%.3f,%llu,%u,0x%x,%u,%u,%u,%u\n", us / 1000.,
           (unsigned long long)row.ust, row.mode, window, stream.skipped,
           stream.shared, stream.missing, stream.backwards);
  }
  if (!stream.reliable())
    return fail("Unreliable Present timestamps: check missing/backwards counts "
                "and interval coverage");
}
