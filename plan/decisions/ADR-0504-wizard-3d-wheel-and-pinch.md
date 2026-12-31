# ADR-0504 — Wizard 3D view: when the wheel zooms, and how pinch zoom works

- **Status:** Accepted
- **Date:** 2026-12-28
- **Decided by:** Matej Strnad (2026-12-28: "Fix all six", the findings of the independent code review of PR 32)
  (plan [0074](../features/0074-wizard-3d-models.md)). Amends ADR-0496 (input of the 3D view).

## Context

The review found that the 3D view took every vertical wheel event, so a wizard page could not be scrolled while
the pointer was over the model, and that the pinch zoom of the plan was missing. On a touch screen the
`ScrollView` around the model (`ViewFrame`) could also take over a drag that was meant to turn the model.

## Options considered

Wheel:

1. **Always zoom (as before).** Rejected: the page stops scrolling at the model.
2. **Zoom only with Ctrl.** Rejected: a user who is already turning the model expects the wheel to zoom.
3. **Zoom with Ctrl, or once the user has acted on the model.** Chosen.

Pinch:

1. **`PinchHandler` in `Illustration.qml`.** Rejected: to keep the drag from the `Flickable` the item must set
   `keepMouseGrab` / `keepTouchGrab`, and a pointer handler does not take a point over from an item that has them
   set (`QQuickPointerHandler::approveGrabTransition()`, Qt 6.8). A second finger that lands while the first one
   turns the model could never start a pinch.
2. **`touchEvent()` and `QNativeGestureEvent` in `HWioModelView`.** Chosen: public `QQuickItem` API, next to the
   other input of the item, nothing new in its QML API.

## Decision

- **Wheel.** It zooms with Ctrl (Cmd on macOS), or while the model has the active focus because the user acted
  on it: a click, a drag, a touch, Tab, or one of its keys. Focus that the program moved there does not count;
  focus that returns with the window or after a popup counts as before. At the zoom limit in the direction of the
  wheel the event is ignored, except with Ctrl. Every ignored event scrolls the page.
- **Touch screen.** One finger turns the model, two fingers zoom by the ratio of their distance. After a pinch
  the finger lifted last does not turn it. A double tap is a double click.
- **Touchpad.** The pinch gesture zooms (macOS and Linux; Windows sends a touchpad pinch as Ctrl + wheel).
- **Grab.** From press to release the item keeps its grab, so the page never takes a drag over. When the grab is
  lost anyway (item hidden, touch cancelled) the drag ends.

## Consequences

- The page cannot be scrolled with a finger that starts on the model; beside it, it can.
- The item handles touch itself, so Qt Quick synthesizes no mouse events for it: the double tap is our own code.
- Touch screens and touchpad gestures are tested with synthetic events; real devices belong to the manual checks.
