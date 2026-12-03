package com.albumdisplay.app.nav

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Modifier
import androidx.navigation.NavController
import androidx.navigation.NavType
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.rememberNavController
import androidx.navigation.navArgument
import androidx.lifecycle.viewmodel.compose.viewModel
import com.albumdisplay.app.AppGraph
import com.albumdisplay.app.home.HomeScreen
import com.albumdisplay.app.home.HomeViewModel
import com.albumdisplay.app.schedule.ScheduleScreen
import com.albumdisplay.app.schedule.ScheduleViewModel
import com.albumdisplay.app.settings.SettingsScreen
import com.albumdisplay.app.settings.SettingsViewModel
import com.albumdisplay.app.setup.SetupMode
import com.albumdisplay.app.setup.SetupScreen
import com.albumdisplay.app.setup.SetupViewModel
import kotlinx.coroutines.flow.first

object Routes {
    const val HOME = "home"
    const val SCHEDULE = "schedule"
    const val SETTINGS = "settings?relink={relink}"
    const val SETUP = "setup/{mode}"

    fun settings(relink: Boolean = false) = "settings?relink=$relink"
    fun setup(mode: SetupMode) = "setup/${mode.name}"
}

/** Starts at setup (Full) when no display is saved, otherwise at home. */
@Composable
fun AppNav(graph: AppGraph, onExit: () -> Unit) {
    val hasDisplay by produceState<Boolean?>(null) { value = graph.store.saved.first() != null }
    val start = when (hasDisplay) {
        null -> return
        true -> Routes.HOME
        false -> Routes.setup(SetupMode.Full)
    }
    val nav = rememberNavController()
    NavHost(nav, startDestination = start) {
        composable(Routes.HOME) {
            val vm = viewModel { HomeViewModel(graph.repository) }
            HomeWithBar(
                onSchedule = { nav.navigate(Routes.SCHEDULE) },
                onSettings = { nav.navigate(Routes.settings()) },
            ) { HomeScreen(vm, onRelink = { nav.navigate(Routes.settings(relink = true)) }) }
        }
        composable(Routes.SCHEDULE) {
            val vm = viewModel { ScheduleViewModel(graph.repository) }
            ScheduleScreen(vm, onDone = { nav.popBackStack() })
        }
        composable(
            Routes.SETTINGS,
            arguments = listOf(navArgument("relink") { type = NavType.BoolType; defaultValue = false }),
        ) { entry ->
            val vm = viewModel { SettingsViewModel(graph.repository, graph.store, graph.signIn) }
            SettingsScreen(
                vm,
                startRelink = entry.arguments?.getBoolean("relink") == true,
                onBack = { nav.popBackStack() },
                onOpenSetup = { nav.navigate(Routes.setup(it)) },
                onDisplayGone = { nav.restartSetup() },
            )
        }
        composable(
            Routes.SETUP,
            arguments = listOf(navArgument("mode") { type = NavType.StringType }),
        ) { entry ->
            val mode = SetupMode.valueOf(entry.arguments?.getString("mode") ?: SetupMode.Full.name)
            val vm = viewModel {
                SetupViewModel(mode, graph.provisioner, graph.finder, graph.store, graph.signIn, graph.apiFactory)
            }
            SetupScreen(
                vm,
                onFinished = { nav.navigate(Routes.HOME) { popUpTo(0) { inclusive = true } } },
                onCancel = { if (nav.previousBackStackEntry != null) nav.popBackStack() else onExit() },
            )
        }
    }
}

private fun NavController.restartSetup() =
    navigate(Routes.setup(SetupMode.Full)) { popUpTo(0) { inclusive = true } }

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun HomeWithBar(onSchedule: () -> Unit, onSettings: () -> Unit, content: @Composable () -> Unit) {
    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text("Album Display") },
                actions = {
                    TextButton(onSchedule) { Text("Schedule") }
                    TextButton(onSettings) { Text("Settings") }
                },
            )
        },
    ) { inner -> Box(Modifier.padding(inner)) { content() } }
}
