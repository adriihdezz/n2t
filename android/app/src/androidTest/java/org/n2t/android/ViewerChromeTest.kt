package org.n2t.android

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.mutableStateOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.hapticfeedback.HapticFeedback
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.unit.dp
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test

class ViewerChromeTest {
    @get:Rule val compose = createComposeRule()

    private val state = mutableStateOf(ViewerChromeState(DesktopStamp(1, 1), imeVisible = false))
    private val actions = mutableListOf<ViewerAction>()
    private val pulses = mutableListOf<HapticFeedbackType>()

    private fun show() {
        val feedback = object : HapticFeedback {
            override fun performHapticFeedback(hapticFeedbackType: HapticFeedbackType) {
                pulses.add(hapticFeedbackType)
            }
        }
        compose.setContent {
            CompositionLocalProvider(LocalHapticFeedback provides feedback) {
                DarkMirrorTheme {
                    Box(Modifier.width(320.dp)) {
                        ViewerChrome(state.value, { actions.add(it) }) {
                            Box(Modifier.fillMaxSize().testTag("viewer"))
                        }
                    }
                }
            }
        }
    }

    @Test fun dockCyclesWithoutMovingControlsOrResizingTheViewer() {
        state.value = state.value.copy(imeVisible = true)
        show()
        val ctrl = compose.onNodeWithText("Ctrl")
        val hide = compose.onNodeWithContentDescription("Hide keyboard")
        fun bounds() = listOf(ctrl, hide, compose.onNodeWithTag("viewer")).map { it.fetchSemanticsNode().boundsInRoot }
        val original = bounds()
        ctrl.performClick()
        compose.onNodeWithText("Esc").performClick()
        compose.onNodeWithContentDescription("Arrows").performClick()
        assertEquals(original, bounds())
        ctrl.assertIsOn()
        compose.onNodeWithContentDescription("Left arrow").performClick()
        compose.onNodeWithContentDescription("Symbols").performClick()
        assertEquals(original, bounds())
        ctrl.assertIsOn()
        val symbols = listOf("|", "~", "-", "/", "_", "\\", "`")
        for (symbol in symbols) {
            compose.onNodeWithText(symbol).assertIsDisplayed()
                .assertWidthIsAtLeast(48.dp).assertHeightIsAtLeast(48.dp).performClick()
        }
        compose.onNodeWithContentDescription("Basic").performClick()
        assertEquals(original, bounds())
        ctrl.assertIsOn()
        compose.onNodeWithText("Tab").performClick()
        hide.performClick()
        compose.runOnIdle { state.value = state.value.copy(imeVisible = false) }
        compose.runOnIdle {
            assertEquals(listOf(ViewerAction.Ctrl(true), ViewerAction.Key(41), ViewerAction.Key(80)) +
                symbols.map { ViewerAction.Symbol(it) } +
                listOf(ViewerAction.Key(43), ViewerCommand.HideKeyboard, ViewerAction.Ctrl(false)), actions)
        }
    }

    @Test fun onlyCommittedHandleActionsGiveFeedbackOnce() {
        show()
        val handle = compose.onNodeWithText("Controls")
        handle.performTouchInput {
            down(center)
            moveBy(Offset(-width / 2f, 0f))
            cancel()
        }
        compose.runOnIdle { state.value = state.value.copy(canSwitch = false) }
        handle.performTouchInput { swipeLeft() }
        compose.runOnIdle { state.value = state.value.copy(canSwitch = true) }
        handle.performTouchInput { swipeLeft() }
        compose.runOnIdle { state.value = state.value.copy(status = "Updated") }
        handle.performTouchInput { longClick() }
        compose.onNodeWithText("Quick create").assertIsDisplayed()
        compose.runOnIdle {
            assertEquals(listOf(ViewerCommand.Next), actions)
            assertEquals(listOf(HapticFeedbackType.KeyboardTap, HapticFeedbackType.LongPress), pulses)
        }
    }
}
