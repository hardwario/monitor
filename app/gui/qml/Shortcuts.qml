// The global keyboard shortcuts (ADR-0051). The key sequences come from the ShortcutRegistry (the
// single source, checked for duplicates); the handlers call AppViewModel.
pragma ComponentBehavior: Bound

import QtQuick
import QtQml.Models
import HardwarioMonitor

Item {
    id: shortcuts

    readonly property ShortcutRegistry registry: AppViewModel.shortcuts

    Shortcut {
        sequence: shortcuts.registry.portableText("tab.new")
        onActivated: AppViewModel.newTab()
    }

    Shortcut {
        sequence: shortcuts.registry.portableText("tab.close")
        onActivated: AppViewModel.closeTab(AppViewModel.currentTab)
    }

    Shortcut {
        sequences: [shortcuts.registry.portableText("tab.next"), shortcuts.registry.portableText("tab.next.alt")]
        onActivated: AppViewModel.nextTab()
    }

    Shortcut {
        sequences: [shortcuts.registry.portableText("tab.previous"), shortcuts.registry.portableText("tab.previous.alt")]
        onActivated: AppViewModel.previousTab()
    }

    Shortcut {
        sequence: shortcuts.registry.portableText("settings.open")
        onActivated: AppViewModel.openSettings("")
    }

    Shortcut {
        sequence: shortcuts.registry.portableText("device.toggle")
        onActivated: AppViewModel.toggleConnection()
    }

    Shortcut {
        sequence: shortcuts.registry.portableText("device.reconnect")
        onActivated: AppViewModel.reconnect()
    }

    Shortcut {
        sequences: [shortcuts.registry.portableText("help.shortcuts"), shortcuts.registry.portableText("help.shortcuts.alt")]
        onActivated: AppViewModel.shortcutOverlayVisible = true
    }

    // Ctrl+1, Ctrl+2, ...: the Nth page the current tab shows, in rail order (ADR-0459).
    Instantiator {
        model: AppViewModel.pageShortcutCount

        delegate: Shortcut {
            id: pageShortcut

            required property int index

            sequence: shortcuts.registry.portableText("page." + (pageShortcut.index + 1))
            onActivated: AppViewModel.showPageNumber(pageShortcut.index + 1)
        }
    }
}
