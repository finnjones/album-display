package com.albumdisplay.app.nav

import androidx.activity.ComponentActivity
import androidx.activity.compose.LocalActivity
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.DateRange
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.dropUnlessResumed
import androidx.navigation.NavController
import androidx.navigation.NavType
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.rememberNavController
import androidx.navigation.navArgument
import androidx.lifecycle.viewmodel.compose.viewModel
import com.albumdisplay.app.AppGraph
import com.albumdisplay.app.BuildConfig
import com.albumdisplay.app.home.HomeScreen
import com.albumdisplay.app.home.HomeViewModel
import com.albumdisplay.app.schedule.ScheduleScreen
import com.albumdisplay.app.schedule.ScheduleViewModel
import com.albumdisplay.app.settings.SettingsScreen
import com.albumdisplay.app.settings.ClockViewModel
import com.albumdisplay.app.settings.SettingsViewModel
import com.albumdisplay.app.settings.UpdatesViewModel
import com.albumdisplay.app.setup.SetupMode
import com.albumdisplay.app.setup.SetupScreen
import com.albumdisplay.app.setup.SetupViewModel
import com.albumdisplay.app.ui.vinyl.VinylRecord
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
            val vm = viewModel { HomeViewModel(graph.repository, graph.store, graph::updateAvailable) }
            HomeWithBar(
                onSchedule = { nav.navigate(Routes.SCHEDULE) },
                onSettings = { nav.navigate(Routes.settings()) },
            ) {
                HomeScreen(
                    vm,
                    onRelink = { nav.navigate(Routes.settings(relink = true)) },
                    onUpdate = { nav.navigate(Routes.settings()) },
                )
            }
        }
        composable(Routes.SCHEDULE) {
            val vm = viewModel { ScheduleViewModel(graph.repository) }
            BackWithBar(onBack = dropUnlessResumed { nav.popBackStack() }) {
                ScheduleScreen(vm, onDone = { nav.popBackStack() })
            }
        }
        composable(
            Routes.SETTINGS,
            arguments = listOf(navArgument("relink") { type = NavType.BoolType; defaultValue = false }),
        ) { entry ->
            val vm = viewModel { SettingsViewModel(graph.repository, graph.store, graph.signIn) }
            val clockVm = viewModel { ClockViewModel(graph.repository) }
            // Owned by the activity, not this back-stack entry: leaving Settings must not cancel a running update.
            val updates = viewModel(viewModelStoreOwner = LocalActivity.current as ComponentActivity) {
                UpdatesViewModel(
                    graph.updateChecker, graph.downloader, graph.apkInstaller, { graph.repository.api() },
                    BuildConfig.VERSION_CODE, BuildConfig.VERSION_NAME, openReleasePage = graph::openReleasePage,
                )
            }
            // With the own-app guide open, the bar's arrow goes back to the settings, as the system's back does.
            BackWithBar(onBack = dropUnlessResumed { if (vm.ownAppOpen.value) vm.closeOwnApp() else nav.popBackStack() }) {
                SettingsScreen(
                    vm,
                    updates,
                    startRelink = entry.arguments?.getBoolean("relink") == true,
                    onBack = { nav.popBackStack() },
                    onOpenSetup = { nav.navigate(Routes.setup(it)) },
                    onDisplayGone = { nav.restartSetup() },
                    clockVm = clockVm,
                )
            }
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

/** Home under the themed bar: a small record and "Album display" in Fraunces, then Schedule and Settings icons. */
@Composable
internal fun HomeWithBar(onSchedule: () -> Unit, onSettings: () -> Unit, content: @Composable () -> Unit) {
    BarScaffold(
        bar = {
            VinylTopBar(
                title = "Album display",
                actions = {
                    IconButton(onSchedule) { Icon(Icons.Filled.DateRange, contentDescription = "Schedule") }
                    IconButton(onSettings) { Icon(Icons.Filled.Settings, contentDescription = "Settings") }
                },
            )
        },
        content = content,
    )
}

/** Schedule and Settings under the same bar, with a back arrow. The screen below carries its own heading. */
@Composable
internal fun BackWithBar(onBack: () -> Unit, content: @Composable () -> Unit) {
    BarScaffold(bar = { VinylTopBar(onBack = onBack) }, content = content)
}

@Composable
private fun BarScaffold(bar: @Composable () -> Unit, content: @Composable () -> Unit) {
    Scaffold(
        topBar = bar,
        containerColor = MaterialTheme.colorScheme.background,
        contentColor = MaterialTheme.colorScheme.onBackground,
    ) { inner -> Box(Modifier.padding(inner)) { content() } }
}

/**
 * The app bar on the background colour. With [onBack] it leads with a back arrow; with a [title] it leads with a
 * small (still) record and the title in Fraunces. Pads itself below the status bar when the app draws edge to edge.
 */
@Composable
internal fun VinylTopBar(
    title: String? = null,
    onBack: (() -> Unit)? = null,
    actions: @Composable RowScope.() -> Unit = {},
) {
    Row(
        Modifier
            .fillMaxWidth()
            .background(MaterialTheme.colorScheme.background)
            .windowInsetsPadding(WindowInsets.statusBars)
            .height(64.dp)
            .padding(start = if (onBack != null) 4.dp else 20.dp, end = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (onBack != null) {
            IconButton(onBack) { Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back") }
        }
        if (title != null) {
            VinylRecord(spinning = false, modifier = Modifier.size(26.dp))
            Text(
                title,
                style = MaterialTheme.typography.titleLarge,
                modifier = Modifier.padding(start = 12.dp),
            )
        }
        Row(Modifier.weight(1f), horizontalArrangement = Arrangement.End, content = actions)
    }
}
