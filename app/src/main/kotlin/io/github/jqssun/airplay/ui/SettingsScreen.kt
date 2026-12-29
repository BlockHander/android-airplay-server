package io.github.jqssun.airplay.ui

import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.RectangleShape
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import io.github.jqssun.airplay.Prefs
import io.github.jqssun.airplay.R
import io.github.jqssun.airplay.appSettingsIntent
import io.github.jqssun.airplay.audio.EqConfig
import io.github.jqssun.airplay.homekit.HomeKitPairingStore
import io.github.jqssun.airplay.viewmodel.MainViewModel
import androidx.compose.ui.res.stringArrayResource
import androidx.compose.ui.res.stringResource
import kotlin.math.roundToInt

@Composable
fun SettingsScreen(viewModel: MainViewModel) {
    val serverName by viewModel.pref(Prefs.SERVER_NAME).collectAsState()
    val h265 by viewModel.pref(Prefs.H265).collectAsState()
    val enforceSdr by viewModel.pref(Prefs.ENFORCE_SDR).collectAsState()
    val directSurfaceRender by viewModel.pref(Prefs.DIRECT_SURFACE_RENDER).collectAsState()
    val swapChroma by viewModel.pref(Prefs.SWAP_CHROMA).collectAsState()
    val theme by viewModel.pref(Prefs.THEME).collectAsState()
    val alacEnabled by viewModel.pref(Prefs.ALAC_ENABLED).collectAsState()
    val aacEnabled by viewModel.pref(Prefs.AAC_ENABLED).collectAsState()
    val resolution by viewModel.pref(Prefs.RESOLUTION).collectAsState()
    val idlePreview by viewModel.pref(Prefs.IDLE_PREVIEW).collectAsState()
    val autoFullscreen by viewModel.pref(Prefs.AUTO_FULLSCREEN).collectAsState()
    val keepScreenOn by viewModel.pref(Prefs.KEEP_SCREEN_ON).collectAsState()
    val advertiseVideo by viewModel.pref(Prefs.ADVERTISE_VIDEO).collectAsState()
    val advertiseMirroring by viewModel.pref(Prefs.ADVERTISE_MIRRORING).collectAsState()
    val advertiseAudio by viewModel.pref(Prefs.ADVERTISE_AUDIO).collectAsState()
    val launchOnConnect by viewModel.pref(Prefs.LAUNCH_ON_CONNECT).collectAsState()
    val wakeOnConnect by viewModel.pref(Prefs.WAKE_ON_CONNECT).collectAsState()
    val closeOnDisconnect by viewModel.pref(Prefs.CLOSE_ON_DISCONNECT).collectAsState()
    val deviceType by viewModel.pref(Prefs.DEVICE_TYPE).collectAsState()
    val airplayEngine by viewModel.pref(Prefs.AIRPLAY_ENGINE).collectAsState()
    val homekitSetupPin by viewModel.pref(Prefs.HOMEKIT_SETUP_PIN).collectAsState()
    val maxFps by viewModel.pref(Prefs.MAX_FPS).collectAsState()
    val overscanned by viewModel.pref(Prefs.OVERSCANNED).collectAsState()
    val requirePin by viewModel.pref(Prefs.REQUIRE_PIN).collectAsState()
    val alwaysAskPin by viewModel.pref(Prefs.ALWAYS_ASK_PIN).collectAsState()
    val allowNewConn by viewModel.pref(Prefs.ALLOW_NEW_CONN).collectAsState()
    val usbOnly by viewModel.pref(Prefs.USB_ONLY).collectAsState()
    val ownMdns by viewModel.pref(Prefs.OWN_MDNS).collectAsState()
    val autoStart by viewModel.pref(Prefs.AUTO_START).collectAsState()
    val bootAutoStart by viewModel.pref(Prefs.BOOT_AUTO_START).collectAsState()
    val runInBackground by viewModel.pref(Prefs.RUN_IN_BACKGROUND).collectAsState()
    val serverPort by viewModel.pref(Prefs.SERVER_PORT).collectAsState()
    val audioLatencyMs by viewModel.pref(Prefs.AUDIO_LATENCY_MS).collectAsState()
    val forceSwAlac by viewModel.pref(Prefs.FORCE_SW_ALAC).collectAsState()
    val forceSwAac by viewModel.pref(Prefs.FORCE_SW_AAC).collectAsState()
    val syncClientVolume by viewModel.pref(Prefs.SYNC_CLIENT_VOLUME).collectAsState()
    val audioChannelMode by viewModel.pref(Prefs.AUDIO_CHANNEL_MODE).collectAsState()
    val audioMuteLeft by viewModel.pref(Prefs.AUDIO_MUTE_LEFT).collectAsState()
    val audioMuteRight by viewModel.pref(Prefs.AUDIO_MUTE_RIGHT).collectAsState()
    val audioInvertLeft by viewModel.pref(Prefs.AUDIO_INVERT_LEFT).collectAsState()
    val audioInvertRight by viewModel.pref(Prefs.AUDIO_INVERT_RIGHT).collectAsState()
    val audioDelayLeftUs by viewModel.pref(Prefs.AUDIO_DELAY_LEFT_US).collectAsState()
    val audioDelayRightUs by viewModel.pref(Prefs.AUDIO_DELAY_RIGHT_US).collectAsState()
    val audioLoudnessEnabled by viewModel.pref(Prefs.AUDIO_LOUDNESS_ENABLED).collectAsState()
    val audioLoudnessRefDb by viewModel.pref(Prefs.AUDIO_LOUDNESS_REF_DB).collectAsState()
    val audioEqEnabled by viewModel.pref(Prefs.AUDIO_EQ_ENABLED).collectAsState()
    val audioEqPreampDb by viewModel.pref(Prefs.AUDIO_EQ_PREAMP_DB).collectAsState()
    val audioEqBands by viewModel.pref(Prefs.AUDIO_EQ_BANDS).collectAsState()
    val audioXoverEnabled by viewModel.pref(Prefs.AUDIO_XOVER_ENABLED).collectAsState()
    val audioXoverHz by viewModel.pref(Prefs.AUDIO_XOVER_HZ).collectAsState()
    val audioXoverSlopeDb by viewModel.pref(Prefs.AUDIO_XOVER_SLOPE_DB).collectAsState()
    val audioXoverTweeter by viewModel.pref(Prefs.AUDIO_XOVER_TWEETER).collectAsState()
    val webUiEnabled by viewModel.pref(Prefs.WEB_UI_ENABLED).collectAsState()
    val webUiPort by viewModel.pref(Prefs.WEB_UI_PORT).collectAsState()
    val debugEnabled by viewModel.pref(Prefs.DEBUG_ENABLED).collectAsState()
    val developerOptions by viewModel.pref(Prefs.DEVELOPER_OPTIONS).collectAsState()
    val keyAllowFrameDrop by viewModel.pref(Prefs.KEY_ALLOW_FRAME_DROP).collectAsState()
    val realtimeDecoderPriority by viewModel.pref(Prefs.KEY_PRIORITY).collectAsState()
    val lowLatency by viewModel.pref(Prefs.LOW_LATENCY).collectAsState()
    val operatingRate by viewModel.pref(Prefs.OPERATING_RATE).collectAsState()
    val scheduledOutputBufferRelease by viewModel.pref(Prefs.SCHEDULED_OUTPUT_BUFFER_RELEASE).collectAsState()
    val benchmarkLog by viewModel.pref(Prefs.BENCHMARK_LOG).collectAsState()
    val audioAutoBuffer by viewModel.pref(Prefs.AUDIO_AUTO_BUFFER).collectAsState()
    val audioCushionMs by viewModel.pref(Prefs.AUDIO_CUSHION_MS).collectAsState()
    val audioAdaptiveStep by viewModel.pref(Prefs.AUDIO_ADAPTIVE_STEP).collectAsState()
    val oboeBufferFrames by viewModel.pref(Prefs.OBOE_BUFFER_FRAMES).collectAsState()
    val tri = listOf(
        Prefs.AUTO to stringResource(R.string.chip_auto),
        Prefs.ON to stringResource(R.string.chip_on),
        Prefs.OFF to stringResource(R.string.chip_off),
    )

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(vertical = 8.dp)
    ) {
        SectionHeader(stringResource(R.string.section_server))

        SettingTextField(
            label = stringResource(R.string.setting_server_name),
            value = serverName,
            onCommit = { viewModel.set(Prefs.SERVER_NAME, it) }
        )

        SettingTextField(
            label = stringResource(R.string.setting_server_port),
            value = serverPort.toString(),
            onCommit = { viewModel.set(Prefs.SERVER_PORT, it.toInt()) },
            range = Prefs.SERVER_PORT.range
        )

        SettingSegmented(
            title = stringResource(R.string.setting_device_type),
            summary = stringResource(
                if (deviceType == Prefs.SPEAKER) R.string.setting_device_type_speaker_desc
                else R.string.setting_device_type_tv_desc
            ),
            value = deviceType,
            options = listOf(
                Prefs.TV to stringResource(R.string.chip_device_tv),
                Prefs.SPEAKER to stringResource(R.string.chip_device_speaker),
            ),
            onValueChange = { viewModel.set(Prefs.DEVICE_TYPE, it) }
        )

        SettingSegmented(
            title = stringResource(R.string.setting_airplay_engine),
            summary = stringResource(
                if (airplayEngine == Prefs.ENGINE_AP2_HOMEKIT) R.string.setting_airplay_engine_ap2_desc
                else R.string.setting_airplay_engine_legacy_desc
            ),
            value = airplayEngine,
            options = listOf(
                Prefs.ENGINE_LEGACY_UXPLAY to stringResource(R.string.chip_engine_legacy),
                Prefs.ENGINE_AP2_HOMEKIT to stringResource(R.string.chip_engine_ap2),
            ),
            onValueChange = { viewModel.set(Prefs.AIRPLAY_ENGINE, it) }
        )

        if (airplayEngine == Prefs.ENGINE_AP2_HOMEKIT) {
            val resetCtx = LocalContext.current
            var resetStatus by remember { mutableStateOf("") }
            ListItem(
                headlineContent = { Text(stringResource(R.string.setting_homekit_setup_code)) },
                supportingContent = { Text(HomeKitPairingStore.formatSetupCode(homekitSetupPin)) },
            )
            ListItem(
                headlineContent = { Text(stringResource(R.string.setting_homekit_reset)) },
                supportingContent = {
                    Text(
                        if (resetStatus.isNotEmpty()) resetStatus
                        else stringResource(R.string.setting_homekit_reset_desc)
                    )
                },
                trailingContent = {
                    TextButton(onClick = {
                        val st = HomeKitPairingStore(resetCtx).reset()
                        runCatching { io.github.jqssun.airplay.bridge.NativeBridge.nativeHomeKitClearControllers() }
                        resetStatus = "Pairing reset (config #${st.configNumber})"
                    }) {
                        Text(stringResource(R.string.btn_reset))
                    }
                }
            )
        }

        SettingSwitch(
            title = stringResource(R.string.setting_boot_auto_start),
            description = stringResource(R.string.setting_boot_auto_start_desc),
            checked = bootAutoStart,
            onCheckedChange = { viewModel.set(Prefs.BOOT_AUTO_START, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_run_in_background),
            description = stringResource(R.string.setting_run_in_background_desc),
            checked = runInBackground,
            onCheckedChange = { viewModel.set(Prefs.RUN_IN_BACKGROUND, it) }
        )

        SectionHeader(stringResource(R.string.section_connection))

        SettingSegmented(
            title = stringResource(R.string.setting_discovery),
            summary = stringResource(if (usbOnly) R.string.setting_discovery_usb_desc else R.string.setting_discovery_all_desc),
            value = usbOnly,
            options = listOf(
                false to stringResource(R.string.chip_all_networks),
                true to stringResource(R.string.chip_usb_only),
            ),
            onValueChange = { viewModel.set(Prefs.USB_ONLY, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_own_mdns),
            description = stringResource(
                if (usbOnly) R.string.setting_own_mdns_usb_desc
                else R.string.setting_own_mdns_desc
            ),
            checked = ownMdns || usbOnly,
            enabled = !usbOnly,
            onCheckedChange = { viewModel.set(Prefs.OWN_MDNS, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_require_pin),
            description = stringResource(R.string.setting_require_pin_desc),
            checked = requirePin,
            onCheckedChange = { viewModel.set(Prefs.REQUIRE_PIN, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_always_ask_pin),
            description = stringResource(R.string.setting_always_ask_pin_desc),
            checked = alwaysAskPin,
            enabled = requirePin,
            onCheckedChange = { viewModel.set(Prefs.ALWAYS_ASK_PIN, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_allow_new_conn),
            description = stringResource(R.string.setting_allow_new_conn_desc),
            checked = allowNewConn,
            onCheckedChange = { viewModel.set(Prefs.ALLOW_NEW_CONN, it) }
        )

        val ctx = LocalContext.current
        val lifecycleOwner = LocalLifecycleOwner.current
        var hasOverlayPermission by remember { mutableStateOf(canAutoLaunch(ctx)) }
        DisposableEffect(lifecycleOwner) {
            val observer = LifecycleEventObserver { _, event ->
                if (event == Lifecycle.Event.ON_RESUME) hasOverlayPermission = canAutoLaunch(ctx)
            }
            lifecycleOwner.lifecycle.addObserver(observer)
            onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
        }
        val needsOverlayPermission = launchOnConnect && !hasOverlayPermission
        val autoLaunch = launchOnConnect && hasOverlayPermission
        ListItem(
            modifier = Modifier
                .dpadFocus(RectangleShape)
                .toggleable(
                    value = autoLaunch,
                    role = Role.Switch,
                    onValueChange = {
                        viewModel.set(Prefs.LAUNCH_ON_CONNECT, it)
                        if (it && !canAutoLaunch(ctx)) _openOverlaySettings(ctx)
                    }
                ),
            headlineContent = { Text(stringResource(R.string.setting_launch_on_connect)) },
            supportingContent = {
                Text(stringResource(
                    if (needsOverlayPermission) R.string.setting_launch_on_connect_no_permission
                    else R.string.setting_launch_on_connect_desc
                ))
            },
            trailingContent = {
                Switch(checked = autoLaunch, onCheckedChange = null)
            }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_wake_on_connect),
            description = stringResource(R.string.setting_wake_on_connect_desc),
            checked = wakeOnConnect,
            onCheckedChange = { viewModel.set(Prefs.WAKE_ON_CONNECT, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_close_on_disconnect),
            description = stringResource(R.string.setting_close_on_disconnect_desc),
            checked = closeOnDisconnect,
            onCheckedChange = { viewModel.set(Prefs.CLOSE_ON_DISCONNECT, it) }
        )

        SectionHeader(stringResource(R.string.section_display))

        SettingSegmented(
            title = stringResource(R.string.setting_theme),
            summary = stringResource(
                when (theme) {
                    Prefs.LIGHT -> R.string.setting_theme_light_desc
                    Prefs.DARK -> R.string.setting_theme_dark_desc
                    else -> R.string.setting_theme_system_desc
                }
            ),
            value = theme,
            options = listOf(
                Prefs.AUTO to stringResource(R.string.chip_theme_system),
                Prefs.LIGHT to stringResource(R.string.chip_theme_light),
                Prefs.DARK to stringResource(R.string.chip_theme_dark),
            ),
            onValueChange = { viewModel.set(Prefs.THEME, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_auto_fullscreen),
            description = stringResource(R.string.setting_auto_fullscreen_desc),
            checked = autoFullscreen,
            onCheckedChange = { viewModel.set(Prefs.AUTO_FULLSCREEN, it) }
        )

        SettingResolution(
            value = resolution,
            onValueChange = { viewModel.set(Prefs.RESOLUTION, it) }
        )

        SettingChipField(
            title = stringResource(R.string.setting_max_fps),
            description = stringResource(R.string.setting_max_fps_desc),
            value = maxFps.toString(),
            presets = listOf("24" to "24", "30" to "30", "60" to "60", "120" to "120"),
            placeholder = stringResource(R.string.setting_max_fps_placeholder),
            keyboardType = KeyboardType.Number,
            onValueChange = { it.toIntOrNull()?.let { v -> viewModel.set(Prefs.MAX_FPS, v) } }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_overscanned),
            description = stringResource(R.string.setting_overscanned_desc),
            checked = overscanned,
            onCheckedChange = { viewModel.set(Prefs.OVERSCANNED, it) }
        )

        SectionHeader(stringResource(R.string.section_decode))

        SettingChips(
            title = stringResource(R.string.setting_h265),
            description = stringResource(R.string.setting_h265_desc),
            value = h265,
            options = tri,
            onValueChange = { viewModel.set(Prefs.H265, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_sw_alac),
            description = stringResource(R.string.setting_sw_alac_desc),
            checked = forceSwAlac,
            onCheckedChange = { viewModel.set(Prefs.FORCE_SW_ALAC, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_sw_aac),
            description = stringResource(R.string.setting_sw_aac_desc),
            checked = forceSwAac,
            onCheckedChange = { viewModel.set(Prefs.FORCE_SW_AAC, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_sync_client_volume),
            description = stringResource(R.string.setting_sync_client_volume_desc),
            checked = syncClientVolume,
            onCheckedChange = { viewModel.set(Prefs.SYNC_CLIENT_VOLUME, it) }
        )

        SectionHeader(stringResource(R.string.section_audio_dsp))

        SettingSegmented(
            title = stringResource(R.string.setting_audio_channel_mode),
            summary = stringResource(
                when (audioChannelMode) {
                    Prefs.CH_MONO -> R.string.setting_audio_channel_mono_desc
                    Prefs.CH_LEFT -> R.string.setting_audio_channel_left_desc
                    Prefs.CH_RIGHT -> R.string.setting_audio_channel_right_desc
                    else -> R.string.setting_audio_channel_stereo_desc
                }
            ),
            value = audioChannelMode,
            options = listOf(
                Prefs.CH_STEREO to stringResource(R.string.chip_ch_stereo),
                Prefs.CH_MONO to stringResource(R.string.chip_ch_mono),
                Prefs.CH_LEFT to stringResource(R.string.chip_ch_left),
                Prefs.CH_RIGHT to stringResource(R.string.chip_ch_right),
            ),
            onValueChange = { viewModel.set(Prefs.AUDIO_CHANNEL_MODE, it) }
        )

        SettingSwitch(
            title = stringResource(R.string.setting_audio_loudness),
            description = stringResource(R.string.setting_audio_loudness_desc),
            checked = audioLoudnessEnabled,
            onCheckedChange = { viewModel.set(Prefs.AUDIO_LOUDNESS_ENABLED, it) }
        )

        if (audioLoudnessEnabled) {
            var refVal by remember(audioLoudnessRefDb) { mutableFloatStateOf(audioLoudnessRefDb.toFloat()) }
            ListItem(
                headlineContent = { Text(stringResource(R.string.setting_audio_loudness_ref)) },
                supportingContent = {
                    Slider(
                        value = refVal,
                        onValueChange = { refVal = it },
                        onValueChangeFinished = { viewModel.set(Prefs.AUDIO_LOUDNESS_REF_DB, refVal.roundToInt()) },
                        valueRange = 0f..20f,
                        steps = 19,
                        modifier = Modifier.dpadFocus().dpadAdjust(
                            onLeft = { viewModel.set(Prefs.AUDIO_LOUDNESS_REF_DB, (audioLoudnessRefDb - 1).coerceIn(0, 20)) },
                            onRight = { viewModel.set(Prefs.AUDIO_LOUDNESS_REF_DB, (audioLoudnessRefDb + 1).coerceIn(0, 20)) }
                        )
                    )
                },
                trailingContent = { Text(stringResource(R.string.loudness_ref_value, refVal.roundToInt())) }
            )
        }

        SettingSwitch(
            title = stringResource(R.string.setting_audio_eq),
            description = stringResource(R.string.setting_audio_eq_desc),
            checked = audioEqEnabled,
            onCheckedChange = { viewModel.set(Prefs.AUDIO_EQ_ENABLED, it) }
        )

        if (audioEqEnabled) {
            var preampVal by remember(audioEqPreampDb) { mutableFloatStateOf(audioEqPreampDb.toFloat()) }
            ListItem(
                headlineContent = { Text(stringResource(R.string.setting_audio_eq_preamp)) },
                supportingContent = {
                    Slider(
                        value = preampVal,
                        onValueChange = { preampVal = it },
                        onValueChangeFinished = { viewModel.set(Prefs.AUDIO_EQ_PREAMP_DB, preampVal.roundToInt()) },
                        valueRange = -24f..0f,
                        steps = 23,
                        modifier = Modifier.dpadFocus().dpadAdjust(
                            onLeft = { viewModel.set(Prefs.AUDIO_EQ_PREAMP_DB, (audioEqPreampDb - 1).coerceIn(-24, 0)) },
                            onRight = { viewModel.set(Prefs.AUDIO_EQ_PREAMP_DB, (audioEqPreampDb + 1).coerceIn(-24, 0)) }
                        )
                    )
                },
                trailingContent = { Text(stringResource(R.string.eq_preamp_value, preampVal.roundToInt())) }
            )

            var showRewDialog by remember { mutableStateOf(false) }
            var showEqEditor by remember { mutableStateOf(false) }
            val allFilters = remember(audioEqBands) { EqConfig.parse(audioEqBands) }
            val activeFilters = allFilters.count { it.enabled }
            ListItem(
                headlineContent = {
                    Text(
                        if (allFilters.isNotEmpty()) stringResource(R.string.setting_audio_eq_bands_summary, activeFilters)
                        else stringResource(R.string.setting_audio_eq_bands_empty)
                    )
                },
                trailingContent = {
                    Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                        TextButton(onClick = { showEqEditor = true }) {
                            Text(stringResource(R.string.btn_edit_eq))
                        }
                        TextButton(onClick = { showRewDialog = true }) {
                            Text(stringResource(R.string.btn_import_rew))
                        }
                        if (allFilters.isNotEmpty()) {
                            TextButton(onClick = { viewModel.set(Prefs.AUDIO_EQ_BANDS, "") }) {
                                Text(stringResource(R.string.btn_clear))
                            }
                        }
                    }
                }
            )
            if (showEqEditor) {
                EqEditorDialog(
                    initialBands = audioEqBands,
                    onSave = {
                        viewModel.set(Prefs.AUDIO_EQ_BANDS, it)
                        showEqEditor = false
                    },
                    onDismiss = { showEqEditor = false },
                )
            }
            if (showRewDialog) {
                var rewText by remember { mutableStateOf("") }
                AlertDialog(
                    onDismissRequest = { showRewDialog = false },
                    title = { Text(stringResource(R.string.dialog_import_rew_title)) },
                    text = {
                        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                            Text(stringResource(R.string.dialog_import_rew_desc))
                            OutlinedTextField(
                                value = rewText,
                                onValueChange = { rewText = it },
                                minLines = 5,
                                maxLines = 10,
                                modifier = Modifier.fillMaxWidth()
                            )
                        }
                    },
                    confirmButton = {
                        TextButton(onClick = {
                            val imported = EqConfig.parseRewText(rewText)
                            if (imported.isNotEmpty()) {
                                viewModel.set(Prefs.AUDIO_EQ_BANDS, EqConfig.serialize(imported))
                            }
                            showRewDialog = false
                        }) { Text(stringResource(R.string.btn_ok)) }
                    },
                    dismissButton = {
                        TextButton(onClick = { showRewDialog = false }) {
                            Text(stringResource(android.R.string.cancel))
                        }
                    }
                )
            }
        }

        SettingSwitch(
            title = stringResource(R.string.setting_web_ui),
            description = stringResource(R.string.setting_web_ui_desc),
            checked = webUiEnabled,
            onCheckedChange = { viewModel.set(Prefs.WEB_UI_ENABLED, it) }
        )

        if (webUiEnabled) {
            SettingTextField(
                label = stringResource(R.string.setting_web_ui_port),
                value = webUiPort.toString(),
                onCommit = { viewModel.set(Prefs.WEB_UI_PORT, it.toInt()) },
                range = Prefs.WEB_UI_PORT.range
            )
        }

        SectionHeader(stringResource(R.string.section_developer))

        SettingSwitch(
            title = stringResource(R.string.setting_developer_options),
            description = stringResource(R.string.setting_developer_options_desc),
            checked = developerOptions,
            onCheckedChange = { viewModel.set(Prefs.DEVELOPER_OPTIONS, it) }
        )

        if (developerOptions) {
            SettingSwitch(
                title = stringResource(R.string.setting_auto_start),
                description = stringResource(R.string.setting_auto_start_desc),
                checked = autoStart,
                onCheckedChange = { viewModel.set(Prefs.AUTO_START, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_keep_screen_on),
                description = stringResource(R.string.setting_keep_screen_on_desc),
                checked = keepScreenOn,
                onCheckedChange = { viewModel.set(Prefs.KEEP_SCREEN_ON, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_idle_preview),
                description = stringResource(R.string.setting_idle_preview_desc),
                checked = idlePreview,
                onCheckedChange = { viewModel.set(Prefs.IDLE_PREVIEW, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_advertise_video),
                description = stringResource(R.string.setting_advertise_video_desc),
                checked = advertiseVideo,
                onCheckedChange = { viewModel.set(Prefs.ADVERTISE_VIDEO, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_advertise_mirroring),
                description = stringResource(R.string.setting_advertise_mirroring_desc),
                checked = advertiseMirroring,
                onCheckedChange = { viewModel.set(Prefs.ADVERTISE_MIRRORING, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_advertise_audio),
                description = stringResource(R.string.setting_advertise_audio_desc),
                checked = advertiseAudio,
                onCheckedChange = { viewModel.set(Prefs.ADVERTISE_AUDIO, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_alac),
                description = stringResource(R.string.setting_alac_desc),
                checked = alacEnabled,
                onCheckedChange = { viewModel.set(Prefs.ALAC_ENABLED, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_aac),
                description = stringResource(R.string.setting_aac_desc),
                checked = aacEnabled,
                onCheckedChange = { viewModel.set(Prefs.AAC_ENABLED, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_key_allow_frame_drop),
                description = stringResource(R.string.setting_key_allow_frame_drop_desc),
                checked = keyAllowFrameDrop,
                onCheckedChange = { viewModel.set(Prefs.KEY_ALLOW_FRAME_DROP, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_enforce_sdr),
                description = stringResource(R.string.setting_enforce_sdr_desc),
                checked = enforceSdr,
                onCheckedChange = { viewModel.set(Prefs.ENFORCE_SDR, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_swap_chroma),
                description = stringResource(R.string.setting_swap_chroma_desc),
                checked = swapChroma,
                onCheckedChange = { viewModel.set(Prefs.SWAP_CHROMA, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_direct_surface_render),
                description = stringResource(R.string.setting_direct_surface_render_desc),
                checked = directSurfaceRender,
                onCheckedChange = { viewModel.set(Prefs.DIRECT_SURFACE_RENDER, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_realtime_decoder_priority),
                description = stringResource(R.string.setting_realtime_decoder_priority_desc),
                checked = realtimeDecoderPriority,
                onCheckedChange = { viewModel.set(Prefs.KEY_PRIORITY, it) }
            )

            SettingChips(
                title = stringResource(R.string.setting_operating_rate),
                description = stringResource(R.string.setting_operating_rate_desc),
                value = operatingRate,
                options = tri,
                onValueChange = { viewModel.set(Prefs.OPERATING_RATE, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_low_latency),
                description = stringResource(R.string.setting_low_latency_desc),
                checked = lowLatency,
                onCheckedChange = { viewModel.set(Prefs.LOW_LATENCY, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_scheduled_output_buffer_release),
                description = stringResource(R.string.setting_scheduled_output_buffer_release_desc),
                checked = scheduledOutputBufferRelease,
                onCheckedChange = { viewModel.set(Prefs.SCHEDULED_OUTPUT_BUFFER_RELEASE, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_audio_delay),
                description = stringResource(R.string.setting_audio_delay_desc),
                checked = audioLatencyMs >= 0,
                onCheckedChange = { viewModel.set(Prefs.AUDIO_LATENCY_MS, if (it) 250 else -1) }
            )

            if (audioLatencyMs >= 0) {
                var sliderVal by remember(audioLatencyMs) { mutableFloatStateOf(audioLatencyMs.toFloat()) }
                ListItem(
                    headlineContent = {
                        Slider(
                            value = sliderVal,
                            onValueChange = { sliderVal = it },
                            onValueChangeFinished = { viewModel.set(Prefs.AUDIO_LATENCY_MS, sliderVal.roundToInt()) },
                            valueRange = 0f..1000f,
                            steps = 19,
                            modifier = Modifier.dpadFocus().dpadAdjust(
                                onLeft = { viewModel.set(Prefs.AUDIO_LATENCY_MS, (audioLatencyMs - 50).coerceIn(0, 1000)) },
                                onRight = { viewModel.set(Prefs.AUDIO_LATENCY_MS, (audioLatencyMs + 50).coerceIn(0, 1000)) }
                            )
                        )
                    },
                    trailingContent = { Text(stringResource(R.string.audio_delay_value, sliderVal.roundToInt())) }
                )
            }

            SettingSwitch(
                title = stringResource(R.string.setting_audio_auto_buffer),
                description = stringResource(R.string.setting_audio_auto_buffer_desc),
                checked = audioAutoBuffer,
                onCheckedChange = { viewModel.set(Prefs.AUDIO_AUTO_BUFFER, it) }
            )

            if (audioAutoBuffer) {
                val maxStep = Prefs.AUDIO_ADAPTIVE_STEP.range.last
                var stepVal by remember(audioAdaptiveStep) { mutableFloatStateOf(audioAdaptiveStep.toFloat()) }
                ListItem(
                    headlineContent = {
                        Slider(
                            value = stepVal,
                            onValueChange = { stepVal = it },
                            onValueChangeFinished = { viewModel.set(Prefs.AUDIO_ADAPTIVE_STEP, stepVal.roundToInt()) },
                            valueRange = 0f..maxStep.toFloat(),
                            steps = maxStep - 1,
                            modifier = Modifier.dpadFocus().dpadAdjust(
                                onLeft = { viewModel.set(Prefs.AUDIO_ADAPTIVE_STEP, (audioAdaptiveStep - 1).coerceIn(0, maxStep)) },
                                onRight = { viewModel.set(Prefs.AUDIO_ADAPTIVE_STEP, (audioAdaptiveStep + 1).coerceIn(0, maxStep)) }
                            )
                        )
                    },
                    trailingContent = {
                        val step = stepVal.roundToInt().coerceIn(0, maxStep)
                        Text(stringResource(R.string.audio_adaptive_value,
                            Prefs.ADAPTIVE_PERCENTILES[step],
                            stringArrayResource(R.array.audio_adaptive_step_names)[step]))
                    }
                )
            } else {
                SettingTextField(
                    label = stringResource(R.string.setting_audio_cushion_ms),
                    value = audioCushionMs.toString(),
                    onCommit = { viewModel.set(Prefs.AUDIO_CUSHION_MS, it.toInt()) },
                    description = stringResource(R.string.setting_audio_cushion_ms_desc),
                    range = Prefs.AUDIO_CUSHION_MS.range
                )
            }

            SettingTextField(
                label = stringResource(R.string.setting_oboe_buffer_frames),
                value = oboeBufferFrames.toString(),
                onCommit = { viewModel.set(Prefs.OBOE_BUFFER_FRAMES, it.toInt()) },
                description = stringResource(R.string.setting_oboe_buffer_frames_desc),
                range = Prefs.OBOE_BUFFER_FRAMES.range
            )


            SettingSwitch(
                title = stringResource(R.string.setting_audio_mute_left),
                description = "",
                checked = audioMuteLeft,
                onCheckedChange = { viewModel.set(Prefs.AUDIO_MUTE_LEFT, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_audio_mute_right),
                description = "",
                checked = audioMuteRight,
                onCheckedChange = { viewModel.set(Prefs.AUDIO_MUTE_RIGHT, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_audio_invert_left),
                description = "",
                checked = audioInvertLeft,
                onCheckedChange = { viewModel.set(Prefs.AUDIO_INVERT_LEFT, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_audio_invert_right),
                description = "",
                checked = audioInvertRight,
                onCheckedChange = { viewModel.set(Prefs.AUDIO_INVERT_RIGHT, it) }
            )

            SettingTextField(
                label = stringResource(R.string.setting_audio_delay_left),
                value = audioDelayLeftUs.toString(),
                onCommit = { viewModel.set(Prefs.AUDIO_DELAY_LEFT_US, it.toInt()) },
                description = stringResource(R.string.setting_audio_delay_us_desc),
                range = Prefs.AUDIO_DELAY_LEFT_US.range
            )

            SettingTextField(
                label = stringResource(R.string.setting_audio_delay_right),
                value = audioDelayRightUs.toString(),
                onCommit = { viewModel.set(Prefs.AUDIO_DELAY_RIGHT_US, it.toInt()) },
                description = stringResource(R.string.setting_audio_delay_us_desc),
                range = Prefs.AUDIO_DELAY_RIGHT_US.range
            )

            SettingSwitch(
                title = stringResource(R.string.setting_audio_xover),
                description = stringResource(R.string.setting_audio_xover_desc),
                checked = audioXoverEnabled,
                onCheckedChange = { viewModel.set(Prefs.AUDIO_XOVER_ENABLED, it) }
            )

            if (audioXoverEnabled) {
                var xoverVal by remember(audioXoverHz) { mutableFloatStateOf(audioXoverHz.toFloat()) }
                ListItem(
                    headlineContent = { Text(stringResource(R.string.setting_audio_xover_hz)) },
                    supportingContent = {
                        Slider(
                            value = xoverVal,
                            onValueChange = { xoverVal = it },
                            onValueChangeFinished = { viewModel.set(Prefs.AUDIO_XOVER_HZ, xoverVal.roundToInt()) },
                            valueRange = 800f..8000f,
                            modifier = Modifier.dpadFocus().dpadAdjust(
                                onLeft = { viewModel.set(Prefs.AUDIO_XOVER_HZ, (audioXoverHz - 100).coerceIn(800, 8000)) },
                                onRight = { viewModel.set(Prefs.AUDIO_XOVER_HZ, (audioXoverHz + 100).coerceIn(800, 8000)) }
                            )
                        )
                    },
                    trailingContent = { Text(stringResource(R.string.xover_hz_value, xoverVal.roundToInt())) }
                )

                SettingSegmented(
                    title = stringResource(R.string.setting_audio_xover_slope),
                    summary = "${audioXoverSlopeDb} dB/oct Linkwitz-Riley",
                    value = audioXoverSlopeDb,
                    options = listOf(12 to "12 dB", 24 to "24 dB", 48 to "48 dB"),
                    onValueChange = { viewModel.set(Prefs.AUDIO_XOVER_SLOPE_DB, it) }
                )

                SettingSegmented(
                    title = stringResource(R.string.setting_audio_xover_tweeter),
                    summary = stringResource(
                        if (audioXoverTweeter == Prefs.CH_LEFT) R.string.chip_ch_left
                        else R.string.chip_ch_right
                    ),
                    value = audioXoverTweeter,
                    options = listOf(
                        Prefs.CH_LEFT to stringResource(R.string.chip_ch_left),
                        Prefs.CH_RIGHT to stringResource(R.string.chip_ch_right),
                    ),
                    onValueChange = { viewModel.set(Prefs.AUDIO_XOVER_TWEETER, it) }
                )
            }

            SettingSwitch(
                title = stringResource(R.string.setting_debug_overlay),
                description = stringResource(R.string.setting_debug_overlay_desc),
                checked = debugEnabled,
                onCheckedChange = { viewModel.set(Prefs.DEBUG_ENABLED, it) }
            )

            SettingSwitch(
                title = stringResource(R.string.setting_benchmark_log),
                description = stringResource(R.string.setting_benchmark_log_desc),
                checked = benchmarkLog,
                onCheckedChange = { viewModel.set(Prefs.BENCHMARK_LOG, it) }
            )
        }
    }
}

private fun canAutoLaunch(ctx: Context): Boolean =
    Build.VERSION.SDK_INT < Build.VERSION_CODES.Q || Settings.canDrawOverlays(ctx)

// overlay settings screen may not exist on some builds
private fun _openOverlaySettings(ctx: Context) {
    val overlay = Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.parse("package:${ctx.packageName}"))
    try {
        ctx.startActivity(overlay.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    } catch (_: ActivityNotFoundException) {
        ctx.startActivity(ctx.appSettingsIntent().addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }
}

@Composable
private fun SectionHeader(title: String) {
    Text(
        text = title,
        style = MaterialTheme.typography.titleSmall,
        color = MaterialTheme.colorScheme.primary,
        modifier = Modifier.padding(horizontal = 16.dp, vertical = 12.dp)
    )
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun SettingResolution(
    value: String,
    onValueChange: (String) -> Unit
) {
    val presets = listOf(
        Prefs.AUTO to stringResource(R.string.chip_auto),
        "1280x720" to "1280x720",
        "1920x1080" to "1920x1080",
        "3840x2160" to "3840x2160"
    )
    val devicePresets = listOf(
        Prefs.PORTRAIT to stringResource(R.string.chip_device_portrait),
        Prefs.LANDSCAPE to stringResource(R.string.chip_device_landscape)
    )
    val isPreset = (presets + devicePresets).any { it.first == value }
    var editing by remember { mutableStateOf(false) }
    val parts = if (!isPreset && value.contains("x")) value.split("x", limit = 2) else listOf("", "")
    var width by remember(value) { mutableStateOf(if (isPreset) "" else parts[0]) }
    var height by remember(value) { mutableStateOf(if (isPreset) "" else parts.getOrElse(1) { "" }) }

    ListItem(
        headlineContent = { Text(stringResource(R.string.setting_resolution)) },
        supportingContent = {
            Column {
                Text(stringResource(R.string.setting_resolution_desc))
                Spacer(Modifier.height(8.dp))
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    @Composable
                    fun presetChip(key: String, label: String) = FilterChip(
                        selected = value == key && !editing,
                        onClick = {
                            editing = false
                            width = ""; height = ""
                            onValueChange(key)
                        },
                        label = { Text(label) },
                        modifier = Modifier.dpadFocus()
                    )
                    presets.forEach { (key, label) -> presetChip(key, label) }
                    FilterChip(
                        selected = !isPreset || editing,
                        onClick = { editing = true },
                        label = { Text(stringResource(R.string.chip_custom)) },
                        modifier = Modifier.dpadFocus()
                    )
                    devicePresets.forEach { (key, label) -> presetChip(key, label) }
                }
                if (editing || !isPreset) {
                    Spacer(Modifier.height(8.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        OutlinedTextField(
                            value = width,
                            onValueChange = { width = it.filter { c -> c.isDigit() }.take(5) },
                            singleLine = true,
                            label = { Text(stringResource(R.string.setting_resolution_width)) },
                            keyboardOptions = KeyboardOptions(
                                keyboardType = KeyboardType.Number,
                                imeAction = ImeAction.Next
                            ),
                            modifier = Modifier.weight(1f)
                        )
                        OutlinedTextField(
                            value = height,
                            onValueChange = { height = it.filter { c -> c.isDigit() }.take(5) },
                            singleLine = true,
                            label = { Text(stringResource(R.string.setting_resolution_height)) },
                            keyboardOptions = KeyboardOptions(
                                keyboardType = KeyboardType.Number,
                                imeAction = ImeAction.Done
                            ),
                            keyboardActions = doneAndHide {
                                val w = width.toIntOrNull()
                                val h = height.toIntOrNull()
                                if (w != null && w > 0 && h != null && h > 0) {
                                    onValueChange("${w}x${h}")
                                    editing = false
                                }
                            },
                            modifier = Modifier.weight(1f)
                        )
                    }
                }
            }
        }
    )
}

@Composable
private fun doneAndHide(commit: () -> Unit): KeyboardActions {
    val keyboard = LocalSoftwareKeyboardController.current
    return KeyboardActions(onDone = { commit(); keyboard?.hide() })
}

@Composable
private fun SettingTextField(
    label: String,
    value: String,
    onCommit: (String) -> Unit,
    description: String? = null,
    range: IntRange? = null
) {
    var text by remember(value) { mutableStateOf(value) }
    val valid = range == null || text.toIntOrNull()?.let { it in range } == true
    fun save() {
        if (valid && text != value) onCommit(text)
    }
    OutlinedTextField(
        value = text,
        onValueChange = { text = if (range == null) it else it.filter { c -> c.isDigit() }.take(6) },
        label = { Text(label) },
        supportingText = description?.let { { Text(it) } },
        singleLine = true,
        isError = !valid,
        keyboardOptions = KeyboardOptions(
            keyboardType = if (range == null) KeyboardType.Text else KeyboardType.Number,
            imeAction = ImeAction.Done
        ),
        keyboardActions = doneAndHide(::save),
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp)
            .padding(bottom = 8.dp)
            .onFocusChanged { if (!it.isFocused) save() }
    )
}

@Composable
private fun SettingChipField(
    title: String,
    description: String,
    value: String,
    presets: List<Pair<String, String>>,
    placeholder: String,
    keyboardType: KeyboardType = KeyboardType.Text,
    onValueChange: (String) -> Unit
) {
    val isPreset = presets.any { it.first == value }
    var editing by remember { mutableStateOf(false) }
    var text by remember(value) { mutableStateOf(if (isPreset) "" else value) }

    ListItem(
        headlineContent = { Text(title) },
        supportingContent = {
            Column {
                Text(description)
                Spacer(Modifier.height(8.dp))
                ChipRow(if (editing) "" else value, presets, { editing = false; text = ""; onValueChange(it) }) {
                    FilterChip(
                        selected = !isPreset || editing,
                        onClick = { editing = true },
                        label = { Text(stringResource(R.string.chip_custom)) },
                        modifier = Modifier.dpadFocus()
                    )
                }
                if (editing || !isPreset) {
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = text,
                        onValueChange = { text = it },
                        singleLine = true,
                        label = { Text(placeholder) },
                        keyboardOptions = KeyboardOptions(
                            keyboardType = keyboardType,
                            imeAction = ImeAction.Done
                        ),
                        keyboardActions = doneAndHide {
                            if (text.isNotBlank()) {
                                onValueChange(text)
                                editing = false
                            }
                        },
                        modifier = Modifier.fillMaxWidth()
                    )
                }
            }
        }
    )
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ChipRow(
    value: String,
    options: List<Pair<String, String>>,
    onSelect: (String) -> Unit,
    trailing: @Composable () -> Unit = {}
) {
    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        options.forEach { (key, label) ->
            FilterChip(
                selected = value == key,
                onClick = { onSelect(key) },
                label = { Text(label) },
                modifier = Modifier.dpadFocus()
            )
        }
        trailing()
    }
}

@Composable
private fun SettingChips(
    title: String,
    description: String,
    value: String,
    options: List<Pair<String, String>>,
    onValueChange: (String) -> Unit
) {
    ListItem(
        headlineContent = { Text(title) },
        supportingContent = {
            Column {
                Text(description)
                Spacer(Modifier.height(8.dp))
                ChipRow(value, options, onValueChange)
            }
        }
    )
}

@Composable
private fun <T> SettingSegmented(
    title: String,
    summary: String,
    value: T,
    options: List<Pair<T, String>>,
    onValueChange: (T) -> Unit
) {
    ListItem(
        headlineContent = { Text(title) },
        supportingContent = {
            Column {
                Spacer(Modifier.height(8.dp))
                SingleChoiceSegmentedButtonRow(Modifier.fillMaxWidth()) {
                    options.forEachIndexed { i, (key, label) ->
                        val shape = SegmentedButtonDefaults.itemShape(i, options.size)
                        SegmentedButton(
                            selected = value == key,
                            onClick = { onValueChange(key) },
                            shape = shape,
                            modifier = Modifier.dpadFocus(shape),
                            label = { Text(label) }
                        )
                    }
                }
                Spacer(Modifier.height(8.dp))
                Text(summary)
            }
        }
    )
}

@Composable
private fun SettingSwitch(
    title: String,
    description: String,
    checked: Boolean,
    enabled: Boolean = true,
    onCheckedChange: (Boolean) -> Unit
) {
    ListItem(
        modifier = Modifier
            .dpadFocus(RectangleShape)
            .toggleable(
                value = checked,
                enabled = enabled,
                role = Role.Switch,
                onValueChange = onCheckedChange
            ),
        headlineContent = {
            Text(
                text = title,
                color = if (enabled) MaterialTheme.colorScheme.onSurface
                else MaterialTheme.colorScheme.onSurface.copy(alpha = 0.38f)
            )
        },
        supportingContent = {
            Text(
                text = description,
                color = if (enabled) MaterialTheme.colorScheme.onSurfaceVariant
                else MaterialTheme.colorScheme.onSurface.copy(alpha = 0.38f)
            )
        },
        trailingContent = { Switch(checked = checked, onCheckedChange = null, enabled = enabled) }
    )
}
