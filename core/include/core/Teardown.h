//
// Created by superhuap on 2026/11/18.
// Adapted from Universal-Dear-ImGui-Hook (MIT), src/uih.cpp
// (ServiceTeardown / TeardownOnRenderThread, simplified for the
// one-backend-per-DLL model).
//

#ifndef HACKFRAMEWORK_TEARDOWN_H
#define HACKFRAMEWORK_TEARDOWN_H

namespace Core
{

    // Called by the backend after the application's present call, in addition
    // to inside the present hook: a teardown requested while the present was
    // under way is released here, by the thread that used the device for the
    // frame and its present. Must run under the frame lock of the backend.
    void ServiceTeardown(void (*teardown)());

    // Requests the rendering thread to run `teardown` at its next present and
    // waits until it did. False on timeout: the request then stays pending, a
    // thread that is presenting releases the overlay after its present
    // returns. The caller releases it itself only once no hook can run (see
    // TeardownPending()), which is what Shutdown() does after waiting for the
    // hooks to drain. Not from DllMain and not from inside a hook.
    bool TeardownOnRenderThread(void (*teardown)(), unsigned timeoutMs = 1000);

    // True while a teardown was requested but not served yet.
    bool TeardownPending();

    // Clears a pending request (e.g. after the caller ran the teardown itself).
    void ResetTeardown();

} // namespace Core

#endif // HACKFRAMEWORK_TEARDOWN_H
