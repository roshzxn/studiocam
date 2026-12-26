package com.studiocam.android

import android.Manifest
import android.annotation.SuppressLint
import android.app.AlertDialog
import android.content.Context
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.net.wifi.WifiManager
import android.os.BatteryManager
import android.os.Build
import android.os.Bundle
import android.os.PowerManager
import android.provider.Settings
import android.text.InputType
import android.view.*
import android.widget.*
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.studiocam.android.camera.Camera2Engine
import com.studiocam.android.intercom.IntercomManager
import com.studiocam.android.network.StudioCamTransport
import com.studiocam.android.ui.FocusReticleView
import com.studiocam.android.ui.StudioCamLogoView
import com.studiocam.android.ui.TallyFrameView
import com.studiocam.android.ui.ViewfinderGridView
import org.json.JSONObject

class MainActivity : AppCompatActivity() {
    private lateinit var transport: StudioCamTransport
    private lateinit var cameraEngine: Camera2Engine
    private lateinit var intercom: IntercomManager
    private var wakeLock: PowerManager.WakeLock? = null
    private var wifiLock: WifiManager.WifiLock? = null

    private lateinit var vfWrap: FrameLayout
    private lateinit var surfaceView: SurfaceView
    private lateinit var gridView: ViewfinderGridView
    private lateinit var focusReticle: FocusReticleView
    private lateinit var tallyFrame: TallyFrameView
    private lateinit var hudLayer: FrameLayout

    private lateinit var tallyPill: TextView
    private lateinit var hubStatsPill: TextView
    private lateinit var micVuBar: ProgressBar
    private lateinit var zoomBadge: TextView
    private lateinit var headsetPill: TextView
    private lateinit var lensesToggleBtn: TextView
    private lateinit var toolsToggleBtn: TextView
    private lateinit var scenesBtn: TextView
    private lateinit var cleanBtn: TextView
    private lateinit var dimBtn: TextView
    private lateinit var proBtn: TextView

    private lateinit var leftRailView: LinearLayout
    private lateinit var rightRailView: LinearLayout
    private lateinit var torchBtn: TextView
    private lateinit var gridCycleBtn: TextView
    private lateinit var pauseBtn: TextView
    private lateinit var copyQuickBtn: TextView
    private lateinit var pttBtn: TextView
    private lateinit var lockBtn: TextView
    private lateinit var pausedOverlay: FrameLayout

    private lateinit var sceneDock: LinearLayout
    private lateinit var customSceneRow: LinearLayout
    private lateinit var dimOverlay: FrameLayout
    private lateinit var cueBanner: LinearLayout
    private lateinit var cueText: TextView

    private lateinit var proPanel: ScrollView
    private var zoomSeekBar: SeekBar? = null
    private var evLabelView: TextView? = null

    private val lensButtons = mutableMapOf<String, TextView>()
    private var currentLens = "wide"
    private var surfaceReady = false
    private var lastTallyState = "standby"
    private var lastCue = ""
    private var currentHubHost = ""
    private var currentHubPin = ""
    private var hubStateLabel = "SCANNING..."
    private val discoveredHubs = linkedMapOf<String, String>()
    private var authPromptVisible = false
    private var statsSuffix = "1080p • --fps"
    private var isDimmed = false
    private var isCleanMode = false
    private var showSceneBar = true
    private var showLensRail = true
    private var showActionRail = true
    private var showStatsChip = true
    private var showIfbChip = true
    private var showTorchBtn = true
    private var showGridBtn = true
    private var showLockBtn = true
    private var showPauseBtn = true
    private var showCopyBtn = true
    private var showPttGroup = true
    private var hasScenesLoaded = false
    private var fillViewfinder = true
    private lateinit var rootFrame: FrameLayout

    private fun dp(v: Int): Int = (v * resources.displayMetrics.density).toInt()
    private fun dpf(v: Float): Float = v * resources.displayMetrics.density

    private fun pillBg(fillHex: String, strokeHex: String? = null, radiusDp: Float = 18f): GradientDrawable =
        GradientDrawable().apply {
            setColor(Color.parseColor(fillHex))
            cornerRadius = dpf(radiusDp)
            if (strokeHex != null) setStroke(dp(1), Color.parseColor(strokeHex))
        }

    private fun makePillButton(
        label: String,
        fillHex: String = "#CC111622",
        textColor: Int = Color.WHITE,
        strokeHex: String? = "#33FFFFFF",
        mono: Boolean = false,
        textSp: Float = 11f,
        padH: Int = 10,
        padV: Int = 6
    ): TextView = TextView(this).apply {
        text = label
        setTextColor(textColor)
        textSize = textSp
        typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
        isSingleLine = true
        gravity = Gravity.CENTER
        background = pillBg(fillHex, strokeHex)
        setPadding(dp(padH), dp(padV), dp(padH), dp(padV))
        isClickable = true
        isFocusable = true
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        window.statusBarColor = Color.TRANSPARENT
        window.navigationBarColor = Color.TRANSPARENT
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.attributes = window.attributes.apply {
                layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
            }
        } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            window.attributes = window.attributes.apply {
                layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            }
        }
        hideSystemBars()

        val prefs = getSharedPreferences("studiocam", Context.MODE_PRIVATE)
        currentHubHost = prefs.getString("hub_host", "") ?: ""
        currentHubPin = prefs.getString("hub_pin", "") ?: ""
        hubStateLabel = if (currentHubHost.isBlank()) "SCANNING..." else currentHubHost
        fillViewfinder = prefs.getBoolean("fill_viewfinder", true)
        showLensRail = prefs.getBoolean("hud_lens_rail", true)
        showActionRail = prefs.getBoolean("hud_action_rail", true)
        showSceneBar = prefs.getBoolean("hud_scene_bar", true)
        showStatsChip = prefs.getBoolean("hud_stats", true)
        showIfbChip = prefs.getBoolean("hud_ifb", true)
        showTorchBtn = prefs.getBoolean("hud_torch", true)
        showGridBtn = prefs.getBoolean("hud_grid", true)
        showLockBtn = prefs.getBoolean("hud_lock", true)
        showPauseBtn = prefs.getBoolean("hud_pause", true)
        showCopyBtn = prefs.getBoolean("hud_copy", true)
        showPttGroup = prefs.getBoolean("hud_ptt", true)

        val devId = Settings.Secure.getString(contentResolver, Settings.Secure.ANDROID_ID) ?: "android-cam"
        transport = StudioCamTransport(devId)
        cameraEngine = Camera2Engine(this)
        intercom = IntercomManager(this)

        val root = FrameLayout(this).apply {
            setBackgroundColor(Color.BLACK)
            clipChildren = true
            clipToPadding = true
        }
        rootFrame = root

        // True Full-Screen Viewfinder Surface (Aspect-Fill edge-to-edge or 16:9 Fit; OBS always gets clean 16:9)
        vfWrap = FrameLayout(this).apply {
            setBackgroundColor(Color.BLACK)
            clipChildren = true
            clipToPadding = true
        }
        surfaceView = SurfaceView(this)
        surfaceView.holder.setFixedSize(1920, 1080)
        vfWrap.addView(surfaceView, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))

        gridView = ViewfinderGridView(this).apply {
            guideMode = ViewfinderGridView.GuideMode.NONE
            visibility = View.GONE
        }
        vfWrap.addView(gridView, FrameLayout.LayoutParams(-1, -1))

        focusReticle = FocusReticleView(this)
        vfWrap.addView(focusReticle, FrameLayout.LayoutParams(-1, -1))
        root.addView(vfWrap, FrameLayout.LayoutParams(-1, -1))

        root.addOnLayoutChangeListener { _, left, top, right, bottom, _, _, _, _ ->
            applyViewfinderLayout(right - left, bottom - top)
        }
        vfWrap.post { applyViewfinderLayout(root.width, root.height) }
        setupViewfinderGestures()

        // Always-visible Broadcast Tally Border Frame
        tallyFrame = TallyFrameView(this)
        root.addView(tallyFrame, FrameLayout.LayoutParams(-1, -1))

        // HUD Overlay Layer (hidden smoothly when Clean Monitor Mode is active)
        hudLayer = FrameLayout(this)
        ViewCompat.setOnApplyWindowInsetsListener(hudLayer) { v, insets ->
            val safe = insets.getInsets(WindowInsetsCompat.Type.displayCutout() or WindowInsetsCompat.Type.systemBars())
            v.setPadding(
                maxOf(safe.left, dp(8)),
                maxOf(safe.top, dp(6)),
                maxOf(safe.right, dp(8)),
                maxOf(safe.bottom, dp(6))
            )
            insets
        }
        root.addView(hudLayer, FrameLayout.LayoutParams(-1, -1))

        // --- TOP BAR: 3 Clean Zones (Tally Left | Stream & Hub Center | Utilities Right) ---
        val topBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(4), dp(2), dp(4), dp(4))
        }

        tallyPill = makePillButton("STANDBY", "#D91C2230", Color.WHITE, "#475569", padH = 12, padV = 6)
        val appLogoTop = StudioCamLogoView(this).apply {
            layoutParams = LinearLayout.LayoutParams(dp(24), dp(24))
        }
        hubStatsPill = makePillButton("● $currentHubHost • 1080p • ${readBatteryPct()}%", "#CC0B0F17", Color.parseColor("#F59E0B"), "#475569", mono = true, padH = 11, padV = 6).apply {
            setOnClickListener { showHubDialog() }
        }
        headsetPill = makePillButton("🔇 MUTED", "#E6F59E0B", Color.BLACK, null, padH = 9, padV = 6).apply {
            setOnClickListener {
                intercom.allowSpeakerOverride = !intercom.allowSpeakerOverride
                refreshHeadsetBadge(intercom.headsetConnected)
            }
        }
        lensesToggleBtn = makePillButton("LENS", "#CC0E1B2E", Color.parseColor("#38BDF8"), "#38BDF8", padH = 9, padV = 6).apply {
            setOnClickListener {
                showLensRail = !showLensRail
                saveHudPref("hud_lens_rail", showLensRail)
                applyHudVisibility()
            }
        }
        toolsToggleBtn = makePillButton("TOOLS", "#CC0E1B2E", Color.parseColor("#38BDF8"), "#38BDF8", padH = 9, padV = 6).apply {
            setOnClickListener {
                showActionRail = !showActionRail
                saveHudPref("hud_action_rail", showActionRail)
                applyHudVisibility()
            }
        }
        scenesBtn = makePillButton("SCENES", "#CC0E1B2E", Color.parseColor("#38BDF8"), "#38BDF8", padH = 9, padV = 6).apply {
            setOnClickListener {
                showSceneBar = !showSceneBar
                saveHudPref("hud_scene_bar", showSceneBar)
                applyHudVisibility()
            }
        }
        cleanBtn = makePillButton("CLEAN", "#CC111622", Color.WHITE, "#334155", padH = 9, padV = 6).apply {
            setOnClickListener { setCleanMonitorMode(true) }
        }
        dimBtn = makePillButton("DIM", "#CC111622", Color.WHITE, "#334155", padH = 9, padV = 6).apply {
            setOnClickListener { toggleDimMode(true) }
        }
        proBtn = makePillButton("⚙ PRO", "#CC1E293B", Color.parseColor("#FACC15"), "#FACC15", padH = 10, padV = 6).apply {
            setOnClickListener {
                proPanel.visibility = if (proPanel.visibility == View.VISIBLE) View.GONE else View.VISIBLE
            }
        }

        topBar.addView(appLogoTop)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(tallyPill)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(hubStatsPill)
        topBar.addView(Space(this), LinearLayout.LayoutParams(0, 1, 1f))
        topBar.addView(headsetPill)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        topBar.addView(lensesToggleBtn)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        topBar.addView(toolsToggleBtn)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        topBar.addView(scenesBtn)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        topBar.addView(cleanBtn)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        topBar.addView(dimBtn)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        topBar.addView(proBtn)
        hudLayer.addView(topBar, FrameLayout.LayoutParams(-1, -2, Gravity.TOP))

        // Floating Zoom Pill (Top-Center below Top Bar — never overlaps Scene Bar)
        zoomBadge = makePillButton("1.0x", "#CC070A0F", Color.parseColor("#FACC15"), "#80FACC15", mono = true, textSp = 12f).apply {
            visibility = View.GONE
        }
        hudLayer.addView(zoomBadge, FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.CENTER_HORIZONTAL).apply {
            topMargin = dp(44)
        })

        // --- DIRECTOR VISUAL CUE BANNER ---
        cueBanner = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            background = pillBg("#FACC15", "#CA8A04", 16f)
            setPadding(dp(14), dp(8), dp(10), dp(8))
            visibility = View.GONE
        }
        cueText = TextView(this).apply {
            setTextColor(Color.BLACK)
            typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
            textSize = 14f
        }
        val ackBtn = makePillButton("👍 COPY", "#111827", Color.WHITE, null).apply {
            setOnClickListener {
                transport.sendCueAck(lastCue)
                cueBanner.visibility = View.GONE
            }
        }
        cueBanner.addView(cueText)
        cueBanner.addView(Space(this), LinearLayout.LayoutParams(dp(10), 1))
        cueBanner.addView(ackBtn)
        hudLayer.addView(cueBanner, FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.CENTER_HORIZONTAL).apply {
            topMargin = dp(46)
        })

        // --- LEFT ERGONOMIC THUMB RAIL (Rear Lenses Only + Torch + Framing Grid) ---
        val leftRail = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            background = pillBg("#C80B0F17", "#28FFFFFF", 18f)
            setPadding(dp(6), dp(8), dp(6), dp(8))
        }
        leftRailView = leftRail
        val leftItemLp = { LinearLayout.LayoutParams(dp(64), -2) }
        listOf("0.5×" to "ultra_wide", "1×" to "wide", "2×" to "telephoto").forEach { (label, lens) ->
            val btn = makePillButton(
                label,
                if (lens == currentLens) "#FACC15" else "#161E2E",
                if (lens == currentLens) Color.BLACK else Color.WHITE,
                if (lens == currentLens) "#FDE047" else "#28FFFFFF",
                textSp = 11f, padH = 6, padV = 7
            ).apply {
                setOnClickListener { selectLens(lens) }
            }
            lensButtons[lens] = btn
            leftRail.addView(btn, leftItemLp())
            leftRail.addView(Space(this), LinearLayout.LayoutParams(0, dp(5)))
        }
        torchBtn = makePillButton("⚡ LED", "#161E2E", Color.WHITE, "#28FFFFFF", textSp = 10f, padH = 5, padV = 7).apply {
            setOnClickListener {
                val on = cameraEngine.toggleTorch()
                background = pillBg(if (on) "#FACC15" else "#161E2E", "#28FFFFFF")
                setTextColor(if (on) Color.BLACK else Color.WHITE)
            }
        }
        leftRail.addView(torchBtn, leftItemLp())
        leftRail.addView(Space(this), LinearLayout.LayoutParams(0, dp(5)))
        gridCycleBtn = makePillButton("⊞ Off", "#161E2E", Color.parseColor("#38BDF8"), "#38BDF8", textSp = 10f, padH = 5, padV = 7).apply {
            setOnClickListener { cycleGridGuide() }
        }
        leftRail.addView(gridCycleBtn, leftItemLp())
        hudLayer.addView(leftRail, FrameLayout.LayoutParams(-2, -2, Gravity.START or Gravity.CENTER_VERTICAL))

        // --- RIGHT ERGONOMIC THUMB RAIL (AE Lock + Pause/Play + Copy + PTT + VU) ---
        val rightRail = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            background = pillBg("#C80B0F17", "#28FFFFFF", 18f)
            setPadding(dp(7), dp(8), dp(7), dp(8))
        }
        rightRailView = rightRail
        val rightItemLp = { LinearLayout.LayoutParams(dp(86), -2) }

        lockBtn = makePillButton("🔓 AE", "#161E2E", Color.WHITE, "#28FFFFFF", textSp = 10f, padH = 6, padV = 7).apply {
            setOnClickListener {
                val next = !cameraEngine.aeAfLocked
                cameraEngine.setAeAfLocked(next)
                text = if (next) "🔒 LOCK" else "🔓 AE"
                background = pillBg(if (next) "#FACC15" else "#161E2E", "#28FFFFFF")
                setTextColor(if (next) Color.BLACK else Color.WHITE)
            }
        }
        rightRail.addView(lockBtn, rightItemLp())
        rightRail.addView(Space(this), LinearLayout.LayoutParams(0, dp(6)))

        pauseBtn = makePillButton("⏸ PAUSE", "#1E293B", Color.WHITE, "#475569", textSp = 10f, padH = 6, padV = 8).apply {
            setOnClickListener { togglePauseVideo() }
        }
        rightRail.addView(pauseBtn, rightItemLp())
        rightRail.addView(Space(this), LinearLayout.LayoutParams(0, dp(6)))

        copyQuickBtn = makePillButton("👍 COPY", "#1D4ED8", Color.WHITE, "#60A5FA", textSp = 10f, padH = 6, padV = 8).apply {
            setOnClickListener {
                transport.sendCueAck(lastCue.ifEmpty { "READY" })
                cueBanner.visibility = View.GONE
                Toast.makeText(this@MainActivity, "Sent COPY ack", Toast.LENGTH_SHORT).show()
            }
        }
        rightRail.addView(copyQuickBtn, rightItemLp())
        rightRail.addView(Space(this), LinearLayout.LayoutParams(0, dp(6)))

        pttBtn = makePillButton("🎙 PTT", "#D97706", Color.WHITE, "#FBBF24", textSp = 11f, padH = 6, padV = 10).apply {
            setOnTouchListener { v, ev ->
                when (ev.action) {
                    MotionEvent.ACTION_DOWN -> {
                        intercom.setPttActive(true)
                        (v as TextView).text = "🔴 TALK"
                        v.background = pillBg("#FF1E2D", "#FCA5A5")
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        intercom.setPttActive(false)
                        (v as TextView).text = "🎙 PTT"
                        v.background = pillBg("#D97706", "#FBBF24")
                    }
                }
                true
            }
        }
        rightRail.addView(pttBtn, rightItemLp())
        rightRail.addView(Space(this), LinearLayout.LayoutParams(0, dp(5)))

        micVuBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply {
            max = 100
            progress = 0
            progressTintList = ColorStateList.valueOf(Color.parseColor("#10B981"))
            progressBackgroundTintList = ColorStateList.valueOf(Color.parseColor("#1E293B"))
            layoutParams = LinearLayout.LayoutParams(dp(74), dp(6))
        }
        rightRail.addView(micVuBar)
        hudLayer.addView(rightRail, FrameLayout.LayoutParams(-2, -2, Gravity.END or Gravity.CENTER_VERTICAL))

        // --- BOTTOM SCENE SWITCHER DOCK (Centered between Rails; 1x PVW • 2x LIVE) ---
        sceneDock = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            background = pillBg("#CC0B0F17", "#2B374F", 16f)
            setPadding(dp(10), dp(5), dp(10), dp(5))
            visibility = View.GONE
        }
        val hintPill = makePillButton("1× PVW • 2× LIVE", "#161E2E", Color.parseColor("#94A3B8"), "#334155", textSp = 9f, padH = 7, padV = 4)
        val sceneScroll = HorizontalScrollView(this).apply {
            isHorizontalScrollBarEnabled = false
        }
        customSceneRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        sceneScroll.addView(customSceneRow)
        sceneDock.addView(hintPill)
        sceneDock.addView(Space(this), LinearLayout.LayoutParams(dp(8), 1))
        sceneDock.addView(sceneScroll, LinearLayout.LayoutParams(-2, -2))
        hudLayer.addView(sceneDock, FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply {
            leftMargin = dp(82)
            rightMargin = dp(104)
            bottomMargin = dp(6)
        })

        // --- PRO SLIDE-OVER DRAWER ---
        proPanel = buildProDrawer()
        hudLayer.addView(proPanel, FrameLayout.LayoutParams(dp(310), -1, Gravity.END).apply {
            topMargin = dp(44)
            bottomMargin = dp(52)
            rightMargin = dp(106)
        })

        // --- CAMERA OFF PAUSE OVERLAY (Over viewfinder so top HUD, Scenes & PTT stay live) ---
        pausedOverlay = FrameLayout(this).apply {
            setBackgroundColor(Color.parseColor("#F506080D"))
            visibility = View.GONE
            isClickable = true
            isFocusable = true
        }
        val pauseCard = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            background = pillBg("#111622", "#334155", 20f)
            setPadding(dp(24), dp(18), dp(24), dp(18))
        }
        val pauseLogo = StudioCamLogoView(this).apply {
            layoutParams = LinearLayout.LayoutParams(dp(56), dp(56))
        }
        val pauseTitle = TextView(this).apply {
            text = "CAMERA OFF (PAUSED)"
            setTextColor(Color.parseColor("#FACC15"))
            textSize = 15f
            typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
            gravity = Gravity.CENTER
        }
        val pauseSub = TextView(this).apply {
            text = "Sensor stopped • OBS deactivated\nScene Switcher & Intercom stay active"
            setTextColor(Color.parseColor("#94A3B8"))
            textSize = 11f
            gravity = Gravity.CENTER
        }
        val resumePill = makePillButton("▶ TURN CAMERA BACK ON", "#E610B981", Color.BLACK, "#6EE7B7", textSp = 12f, padH = 16, padV = 9).apply {
            setOnClickListener { togglePauseVideo() }
        }
        pauseCard.addView(pauseLogo)
        pauseCard.addView(Space(this), LinearLayout.LayoutParams(1, dp(10)))
        pauseCard.addView(pauseTitle)
        pauseCard.addView(Space(this), LinearLayout.LayoutParams(1, dp(4)))
        pauseCard.addView(pauseSub)
        pauseCard.addView(Space(this), LinearLayout.LayoutParams(1, dp(12)))
        pauseCard.addView(resumePill)
        pausedOverlay.addView(pauseCard, FrameLayout.LayoutParams(-2, -2, Gravity.CENTER))
        vfWrap.addView(pausedOverlay, FrameLayout.LayoutParams(-1, -1))

        // --- OLED BATTERY-SAVER DIM OVERLAY ---
        dimOverlay = FrameLayout(this).apply {
            setBackgroundColor(Color.parseColor("#EE000000"))
            visibility = View.GONE
            setOnClickListener { toggleDimMode(false) }
        }
        dimOverlay.addView(TextView(this).apply {
            text = "POWER SAVE DIM MODE\nStream continues • Tap screen to wake"
            setTextColor(Color.parseColor("#64748B"))
            gravity = Gravity.CENTER
            textSize = 14f
            typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
        }, FrameLayout.LayoutParams(-2, -2, Gravity.CENTER))
        root.addView(dimOverlay, FrameLayout.LayoutParams(-1, -1))

        setContentView(root)
        applyHudVisibility()
        wireCallbacks()
        acquireKeepAwakeLocks()
        ensurePermissions()
    }

    private fun saveHudPref(key: String, value: Boolean) {
        getSharedPreferences("studiocam", Context.MODE_PRIVATE).edit().putBoolean(key, value).apply()
    }

    private fun styleTogglePill(btn: TextView, visible: Boolean) {
        btn.background = pillBg(if (visible) "#CC0E1B2E" else "#CC111622", if (visible) "#38BDF8" else "#334155")
        btn.setTextColor(if (visible) Color.parseColor("#38BDF8") else Color.parseColor("#64748B"))
    }

    private fun applyHudVisibility() {
        hubStatsPill.visibility = if (showStatsChip) View.VISIBLE else View.GONE
        headsetPill.visibility = if (showIfbChip) View.VISIBLE else View.GONE
        leftRailView.visibility = if (showLensRail) View.VISIBLE else View.GONE
        rightRailView.visibility = if (showActionRail) View.VISIBLE else View.GONE
        sceneDock.visibility = if (showSceneBar && hasScenesLoaded) View.VISIBLE else View.GONE

        torchBtn.visibility = if (showTorchBtn) View.VISIBLE else View.GONE
        gridCycleBtn.visibility = if (showGridBtn) View.VISIBLE else View.GONE
        lockBtn.visibility = if (showLockBtn) View.VISIBLE else View.GONE
        pauseBtn.visibility = if (showPauseBtn) View.VISIBLE else View.GONE
        copyQuickBtn.visibility = if (showCopyBtn) View.VISIBLE else View.GONE
        pttBtn.visibility = if (showPttGroup) View.VISIBLE else View.GONE
        micVuBar.visibility = if (showPttGroup) View.VISIBLE else View.GONE

        styleTogglePill(lensesToggleBtn, showLensRail)
        styleTogglePill(toolsToggleBtn, showActionRail)
        styleTogglePill(scenesBtn, showSceneBar)
    }

    @SuppressLint("WakelockTimeout")
    private fun acquireKeepAwakeLocks() {
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        try {
            if (wakeLock == null) {
                val pm = getSystemService(Context.POWER_SERVICE) as PowerManager
                wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "StudioCam::CameraWakeLock")
            }
            if (wakeLock?.isHeld == false) wakeLock?.acquire()
        } catch (_: Exception) {}
        try {
            if (wifiLock == null) {
                val wm = applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
                val mode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    WifiManager.WIFI_MODE_FULL_LOW_LATENCY
                } else {
                    @Suppress("DEPRECATION")
                    WifiManager.WIFI_MODE_FULL_HIGH_PERF
                }
                wifiLock = wm.createWifiLock(mode, "StudioCam::LowLatencyWifi")
            }
            if (wifiLock?.isHeld == false) wifiLock?.acquire()
        } catch (_: Exception) {}
    }

    private fun releaseKeepAwakeLocks() {
        try { if (wakeLock?.isHeld == true) wakeLock?.release() } catch (_: Exception) {}
        try { if (wifiLock?.isHeld == true) wifiLock?.release() } catch (_: Exception) {}
    }

    private fun cycleGridGuide() {
        val modes = ViewfinderGridView.GuideMode.values()
        val next = modes[(gridView.guideMode.ordinal + 1) % modes.size]
        gridView.guideMode = next
        gridCycleBtn.text = "⊞ ${next.label}"
        gridView.visibility = if (next == ViewfinderGridView.GuideMode.NONE) View.GONE else View.VISIBLE
    }

    private fun setCleanMonitorMode(clean: Boolean) {
        isCleanMode = clean
        proPanel.visibility = View.GONE
        hudLayer.visibility = if (clean) View.GONE else View.VISIBLE
        if (clean) {
            Toast.makeText(this, "Clean Monitor — tap anywhere to show HUD", Toast.LENGTH_SHORT).show()
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupViewfinderGestures() {
        val scaleDetector = ScaleGestureDetector(this, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
            override fun onScale(detector: ScaleGestureDetector): Boolean {
                val nextZoom = cameraEngine.setZoom(cameraEngine.zoomRatio * detector.scaleFactor)
                showZoomBadge(nextZoom)
                zoomSeekBar?.progress = ((nextZoom - 1.0f) * 10f).toInt().coerceIn(0, 50)
                return true
            }
        })

        val tapDetector = GestureDetector(this, object : GestureDetector.SimpleOnGestureListener() {
            override fun onSingleTapConfirmed(e: MotionEvent): Boolean {
                if (isCleanMode) {
                    setCleanMonitorMode(false)
                    return true
                }
                if (proPanel.visibility == View.VISIBLE) {
                    proPanel.visibility = View.GONE
                    return true
                }
                val sw = surfaceView.width.toFloat().coerceAtLeast(1f)
                val sh = surfaceView.height.toFloat().coerceAtLeast(1f)
                val normX = ((e.x - surfaceView.left) / sw).coerceIn(0.02f, 0.98f)
                val normY = ((e.y - surfaceView.top) / sh).coerceIn(0.02f, 0.98f)
                focusReticle.showTap(e.x, e.y, cameraEngine.getExposureLabel())
                cameraEngine.triggerTapToFocus(normX, normY)
                return true
            }

            override fun onDoubleTap(e: MotionEvent): Boolean {
                if (isCleanMode) {
                    setCleanMonitorMode(false)
                } else {
                    val z = cameraEngine.setZoom(1.0f)
                    showZoomBadge(z)
                    zoomSeekBar?.progress = 0
                }
                return true
            }
        })

        vfWrap.setOnTouchListener { _, event ->
            scaleDetector.onTouchEvent(event)
            if (!scaleDetector.isInProgress) {
                tapDetector.onTouchEvent(event)
            }
            true
        }
    }

    private val hideZoomRunnable = Runnable { zoomBadge.visibility = View.GONE }
    private fun showZoomBadge(zoom: Float) {
        zoomBadge.removeCallbacks(hideZoomRunnable)
        zoomBadge.text = "${"%.1f".format(zoom)}x"
        zoomBadge.visibility = View.VISIBLE
        zoomBadge.postDelayed(hideZoomRunnable, 1400L)
    }

    private fun togglePauseVideo() {
        val nextPaused = !cameraEngine.videoPaused
        cameraEngine.setVideoPaused(nextPaused)
        pausedOverlay.visibility = if (nextPaused) View.VISIBLE else View.GONE
        if (nextPaused) {
            torchBtn.background = pillBg("#161E2E", "#28FFFFFF")
            torchBtn.setTextColor(Color.WHITE)
            pauseBtn.text = "▶ PLAY"
            pauseBtn.background = pillBg("#E610B981", "#6EE7B7")
            pauseBtn.setTextColor(Color.BLACK)
        } else {
            acquireKeepAwakeLocks()
            pauseBtn.text = "⏸ PAUSE"
            pauseBtn.background = pillBg("#1E293B", "#475569")
            pauseBtn.setTextColor(Color.WHITE)
        }
        transport.sendTelemetry(readBatteryPct(), intercom.headsetConnected, "ifb_one_way", nextPaused)
    }

    private fun toggleDimMode(dim: Boolean) {
        isDimmed = dim
        dimOverlay.visibility = if (dim) View.VISIBLE else View.GONE
        val lp = window.attributes
        lp.screenBrightness = if (dim) 0.02f else WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE
        window.attributes = lp
    }

    private fun buildProDrawer(): ScrollView {
        val scroll = ScrollView(this).apply {
            background = pillBg("#F00C1018", "#334155", 16f)
            setPadding(dp(14), dp(12), dp(14), dp(14))
            visibility = View.GONE
        }
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        fun styleChoice(active: TextView, vararg others: TextView) {
            active.background = pillBg("#FACC15", "#FDE047"); active.setTextColor(Color.BLACK)
            others.forEach {
                it.background = pillBg("#161E2E", "#334155"); it.setTextColor(Color.WHITE)
            }
        }

        box.addView(makeSectionTitle("VIDEO & STREAM"))
        val resRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val btn1080 = makePillButton("1080p", "#FACC15", Color.BLACK, "#FDE047")
        val btn720 = makePillButton("720p", "#161E2E", Color.WHITE, "#334155")
        val btn30 = makePillButton("30 FPS", "#FACC15", Color.BLACK, "#FDE047")
        val btn60 = makePillButton("60 FPS", "#161E2E", Color.WHITE, "#334155")
        btn1080.setOnClickListener {
            surfaceView.holder.setFixedSize(1920, 1080); cameraEngine.setResolution(1920, 1080); styleChoice(btn1080, btn720)
        }
        btn720.setOnClickListener {
            surfaceView.holder.setFixedSize(1280, 720); cameraEngine.setResolution(1280, 720); styleChoice(btn720, btn1080)
        }
        btn30.setOnClickListener { cameraEngine.setCodecAndFps(cameraEngine.useHevc, 30); styleChoice(btn30, btn60) }
        btn60.setOnClickListener { cameraEngine.setCodecAndFps(cameraEngine.useHevc, 60); styleChoice(btn60, btn30) }
        resRow.addView(btn1080); resRow.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        resRow.addView(btn720); resRow.addView(Space(this), LinearLayout.LayoutParams(dp(8), 1))
        resRow.addView(btn30); resRow.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        resRow.addView(btn60)
        box.addView(resRow)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(7)))

        val codecBrRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val btnH264 = makePillButton("H264", "#FACC15", Color.BLACK, "#FDE047")
        val btnHevc = makePillButton("HEVC", "#161E2E", Color.WHITE, "#334155")
        val btn6M = makePillButton("6M", "#161E2E", Color.WHITE, "#334155")
        val btn12M = makePillButton("12M", "#FACC15", Color.BLACK, "#FDE047")
        val btn18M = makePillButton("18M", "#161E2E", Color.WHITE, "#334155")
        btnH264.setOnClickListener { cameraEngine.setCodecAndFps(false, cameraEngine.currentFps); styleChoice(btnH264, btnHevc) }
        btnHevc.setOnClickListener { cameraEngine.setCodecAndFps(true, cameraEngine.currentFps); styleChoice(btnHevc, btnH264) }
        btn6M.setOnClickListener { cameraEngine.setBitrateMbps(6); styleChoice(btn6M, btn12M, btn18M) }
        btn12M.setOnClickListener { cameraEngine.setBitrateMbps(12); styleChoice(btn12M, btn6M, btn18M) }
        btn18M.setOnClickListener { cameraEngine.setBitrateMbps(18); styleChoice(btn18M, btn6M, btn12M) }
        codecBrRow.addView(btnH264); codecBrRow.addView(Space(this), LinearLayout.LayoutParams(dp(4), 1))
        codecBrRow.addView(btnHevc); codecBrRow.addView(Space(this), LinearLayout.LayoutParams(dp(8), 1))
        codecBrRow.addView(btn6M); codecBrRow.addView(Space(this), LinearLayout.LayoutParams(dp(4), 1))
        codecBrRow.addView(btn12M); codecBrRow.addView(Space(this), LinearLayout.LayoutParams(dp(4), 1))
        codecBrRow.addView(btn18M)
        box.addView(codecBrRow)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(7)))

        val aspectRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val btnFill = makePillButton("FULL FILL", if (fillViewfinder) "#FACC15" else "#161E2E", if (fillViewfinder) Color.BLACK else Color.WHITE, if (fillViewfinder) "#FDE047" else "#334155")
        val btnFit = makePillButton("16:9 FIT", if (!fillViewfinder) "#FACC15" else "#161E2E", if (!fillViewfinder) Color.BLACK else Color.WHITE, if (!fillViewfinder) "#FDE047" else "#334155")
        btnFill.setOnClickListener {
            fillViewfinder = true
            getSharedPreferences("studiocam", Context.MODE_PRIVATE).edit().putBoolean("fill_viewfinder", true).apply()
            styleChoice(btnFill, btnFit)
            applyViewfinderLayout(rootFrame.width, rootFrame.height)
        }
        btnFit.setOnClickListener {
            fillViewfinder = false
            getSharedPreferences("studiocam", Context.MODE_PRIVATE).edit().putBoolean("fill_viewfinder", false).apply()
            styleChoice(btnFit, btnFill)
            applyViewfinderLayout(rootFrame.width, rootFrame.height)
        }
        aspectRow.addView(btnFill); aspectRow.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1)); aspectRow.addView(btnFit)
        box.addView(aspectRow)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(12)))

        box.addView(makeSectionTitle("EXPOSURE & OPTICS"))
        val evRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        val evMinus = makePillButton("EV −", "#161E2E", Color.WHITE, "#334155")
        val evVal = makePillButton("EV +0.0", "#0B0F17", Color.parseColor("#38BDF8"), "#334155", mono = true)
        evLabelView = evVal
        val evPlus = makePillButton("EV +", "#161E2E", Color.WHITE, "#334155")
        evMinus.setOnClickListener {
            val l = cameraEngine.adjustExposureSteps(-1); evVal.text = l; focusReticle.updateEvBadge(l)
        }
        evPlus.setOnClickListener {
            val l = cameraEngine.adjustExposureSteps(1); evVal.text = l; focusReticle.updateEvBadge(l)
        }
        evRow.addView(evMinus); evRow.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        evRow.addView(evVal, LinearLayout.LayoutParams(0, -2, 1f))
        evRow.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1)); evRow.addView(evPlus)
        box.addView(evRow)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(8)))

        fun addSlider(title: String, minVal: Int, maxVal: Int, initVal: Int, unit: String, onSet: (Int, TextView) -> Unit): SeekBar {
            val lbl = TextView(this).apply {
                text = "$title: $initVal$unit"
                setTextColor(Color.parseColor("#CBD5E1"))
                textSize = 11f
                typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
            }
            val bar = SeekBar(this).apply {
                max = maxVal - minVal
                progress = initVal - minVal
                setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                    override fun onProgressChanged(sb: SeekBar?, p: Int, fromUser: Boolean) {
                        val v = minVal + p
                        lbl.text = "$title: $v$unit"
                        if (fromUser) onSet(v, lbl)
                    }
                    override fun onStartTrackingTouch(sb: SeekBar?) {}
                    override fun onStopTrackingTouch(sb: SeekBar?) {}
                })
            }
            box.addView(lbl); box.addView(bar); box.addView(Space(this), LinearLayout.LayoutParams(1, dp(6)))
            return bar
        }

        addSlider("ISO", 100, 3200, 400, "") { iso, _ -> cameraEngine.applyRemoteCommand(JSONObject().put("iso", iso)) }
        addSlider("WB Kelvin", 2800, 7500, 4800, "K") { k, _ -> cameraEngine.applyRemoteCommand(JSONObject().put("wbKelvin", k)) }
        addSlider("Manual Focus", 0, 100, 50, "%") { pct, _ -> cameraEngine.applyRemoteCommand(JSONObject().put("focusDist", pct / 100.0)) }
        zoomSeekBar = addSlider("Zoom", 10, 60, 10, "x") { z10, lbl ->
            val z = z10 / 10.0f
            lbl.text = "Zoom: ${"%.1f".format(z)}x"
            cameraEngine.setZoom(z)
        }

        val autoBtn = makePillButton("Reset Auto AE / AF / AWB", "#1D4ED8", Color.WHITE, "#60A5FA").apply {
            setOnClickListener {
                cameraEngine.resetToAuto()
                zoomSeekBar?.progress = 0
                evLabelView?.text = "EV +0.0"
                lockBtn.text = "🔓 AE"
                lockBtn.background = pillBg("#161E2E", "#28FFFFFF"); lockBtn.setTextColor(Color.WHITE)
                showZoomBadge(1.0f)
            }
        }
        box.addView(autoBtn)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(12)))

        box.addView(makeSectionTitle("CUSTOMIZE HUD (TAP TO HIDE / SHOW)"))
        fun makeHudChip(label: String, prefKey: String, initOn: Boolean, onFlip: (Boolean) -> Unit): TextView {
            var state = initOn
            return makePillButton(label, if (state) "#0E1B2E" else "#111622", Color.parseColor(if (state) "#38BDF8" else "#64748B"), if (state) "#38BDF8" else "#334155", textSp = 10f, padH = 8, padV = 6).apply {
                setOnClickListener {
                    state = !state
                    saveHudPref(prefKey, state)
                    onFlip(state)
                    styleTogglePill(this, state)
                    applyHudVisibility()
                }
            }
        }
        val hudRow1 = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        hudRow1.addView(makeHudChip("STATS", "hud_stats", showStatsChip) { showStatsChip = it }); hudRow1.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        hudRow1.addView(makeHudChip("IFB EAR", "hud_ifb", showIfbChip) { showIfbChip = it }); hudRow1.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        hudRow1.addView(makeHudChip("LED", "hud_torch", showTorchBtn) { showTorchBtn = it }); hudRow1.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        hudRow1.addView(makeHudChip("GRID", "hud_grid", showGridBtn) { showGridBtn = it })
        box.addView(hudRow1)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(6)))

        val hudRow2 = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        hudRow2.addView(makeHudChip("AE LOCK", "hud_lock", showLockBtn) { showLockBtn = it }); hudRow2.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        hudRow2.addView(makeHudChip("PAUSE", "hud_pause", showPauseBtn) { showPauseBtn = it }); hudRow2.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        hudRow2.addView(makeHudChip("COPY", "hud_copy", showCopyBtn) { showCopyBtn = it }); hudRow2.addView(Space(this), LinearLayout.LayoutParams(dp(5), 1))
        hudRow2.addView(makeHudChip("PTT+VU", "hud_ptt", showPttGroup) { showPttGroup = it })
        box.addView(hudRow2)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(12)))

        box.addView(makeSectionTitle("AUDIO & HUB"))
        val camMicToggle = CheckBox(this).apply {
            text = "Capture Phone Mic PCM (Bypassed in OBS Mixer)"
            setTextColor(Color.parseColor("#94A3B8"))
            isChecked = false
            setOnCheckedChangeListener { _, checked -> cameraEngine.camAudioEnabled = checked }
        }
        box.addView(camMicToggle)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(6)))

        val autoDiscoverBtn = makePillButton("Auto-Discover OBS PC (UDP)", "#1E3A8A", Color.WHITE, "#60A5FA").apply {
            setOnClickListener {
                transport.discoverHub()
                Toast.makeText(this@MainActivity, "Scanning LAN for OBS StudioCam Hub...", Toast.LENGTH_SHORT).show()
            }
        }
        box.addView(autoDiscoverBtn)
        scroll.addView(box)
        return scroll
    }

    private fun makeSectionTitle(txt: String): TextView = TextView(this).apply {
        text = txt
        setTextColor(Color.parseColor("#FACC15"))
        textSize = 10f
        typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
        setPadding(0, 0, 0, dp(6))
    }

    private fun selectLens(lens: String) {
        currentLens = lens
        cameraEngine.openLens(lens)
        zoomSeekBar?.progress = 0
        lensButtons.forEach { (k, btn) ->
            val active = (k == lens)
            btn.background = pillBg(if (active) "#FACC15" else "#161E2E", if (active) "#FDE047" else "#28FFFFFF")
            btn.setTextColor(if (active) Color.BLACK else Color.WHITE)
        }
    }

    private fun refreshHeadsetBadge(hasEar: Boolean) {
        runOnUiThread {
            if (hasEar) {
                headsetPill.text = "🎧 IFB"
                headsetPill.background = pillBg("#E610B981", null)
                headsetPill.setTextColor(Color.BLACK)
            } else if (intercom.allowSpeakerOverride) {
                headsetPill.text = "🔊 SPK"
                headsetPill.background = pillBg("#E6EF4444", null)
                headsetPill.setTextColor(Color.WHITE)
            } else {
                headsetPill.text = "🔇 MUTED"
                headsetPill.background = pillBg("#E6F59E0B", null)
                headsetPill.setTextColor(Color.BLACK)
            }
        }
    }

    private fun refreshHubStatsPill() {
        val online = transport.isHubConnected
        val col = if (online) "#10B981" else "#F59E0B"
        hubStatsPill.text = "● $hubStateLabel • $statsSuffix • ${readBatteryPct()}%"
        hubStatsPill.setTextColor(Color.parseColor(col))
        hubStatsPill.background = pillBg("#CC0B0F17", if (online) "#10B981" else "#475569")
    }

    private fun showHubDialog(authErrorMsg: String? = null) {
        val wrap = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(10), dp(16), dp(6))
        }
        if (discoveredHubs.isNotEmpty()) {
            val discLbl = TextView(this).apply {
                text = "Discovered OBS PCs (tap to fill):"
                textSize = 11f
                setTextColor(Color.parseColor("#94A3B8"))
            }
            wrap.addView(discLbl)
            for ((ip, name) in discoveredHubs) {
                val chip = makePillButton("$name ($ip)", "#1E293B", Color.WHITE, "#38BDF8", textSp = 11f)
                wrap.addView(chip)
                wrap.addView(Space(this), LinearLayout.LayoutParams(1, dp(4)))
                chip.setOnClickListener {
                    (wrap.findViewWithTag<EditText>("ip_box"))?.setText(ip)
                }
            }
        }
        val ipInput = EditText(this).apply {
            tag = "ip_box"
            hint = "OBS PC IP (blank = auto-discover / USB)"
            setText(currentHubHost)
            inputType = InputType.TYPE_CLASS_TEXT
            typeface = Typeface.MONOSPACE
        }
        val pinInput = EditText(this).apply {
            hint = "OBS Dock Pairing PIN"
            setText(currentHubPin)
            inputType = InputType.TYPE_CLASS_NUMBER
            typeface = Typeface.MONOSPACE
        }
        wrap.addView(ipInput)
        wrap.addView(Space(this), LinearLayout.LayoutParams(1, dp(6)))
        wrap.addView(pinInput)

        AlertDialog.Builder(this)
            .setTitle(if (authErrorMsg != null) "StudioCam Pairing PIN Required" else "OBS Studio Hub & Pairing")
            .setMessage(authErrorMsg ?: "Enter your OBS PC IP (or leave blank to auto-discover) and the Pairing PIN shown in OBS Dock:")
            .setView(wrap)
            .setPositiveButton("Connect") { _, _ ->
                val ip = ipInput.text.toString().trim()
                val pin = pinInput.text.toString().trim()
                currentHubHost = ip
                currentHubPin = pin
                getSharedPreferences("studiocam", Context.MODE_PRIVATE).edit()
                    .putString("hub_host", ip)
                    .putString("hub_pin", pin)
                    .apply()
                hubStateLabel = if (ip.isBlank()) "SCANNING..." else ip
                refreshHubStatsPill()
                transport.reconnectHub(ip, pin)
            }
            .setNeutralButton("Auto-Discover") { _, _ ->
                transport.discoverHub()
                Toast.makeText(this, "Scanning LAN for OBS PC...", Toast.LENGTH_SHORT).show()
            }
            .setNegativeButton("Cancel", null)
            .setOnDismissListener { authPromptVisible = false }
            .show()
    }

    private fun readBatteryPct(): Int {
        val bm = getSystemService(Context.BATTERY_SERVICE) as? BatteryManager
        return bm?.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)?.coerceIn(0, 100) ?: 100
    }

    private fun wireCallbacks() {
        cameraEngine.onEncodedNAL = { nal, isKey, isHevc, pts ->
            transport.sendVideoNAL(nal, isKey, isHevc, pts)
        }
        cameraEngine.onCamAudioPcm = { pcm, pts ->
            if (cameraEngine.camAudioEnabled) transport.sendCamAudioPcm(pcm, pts)
        }
        cameraEngine.onMicLevel = { lvl ->
            runOnUiThread {
                val pct = (lvl * 100f).toInt().coerceIn(0, 100)
                micVuBar.progress = pct
                val tint = when {
                    pct > 85 -> "#EF4444"
                    pct > 55 -> "#FACC15"
                    else -> "#10B981"
                }
                micVuBar.progressTintList = ColorStateList.valueOf(Color.parseColor(tint))
            }
        }
        transport.onHubDiscovered = { ip, hostName ->
            runOnUiThread {
                discoveredHubs[ip] = hostName
                if (!transport.isHubConnected && (currentHubHost.isBlank() || ip != currentHubHost) && !ip.startsWith("127.")) {
                    currentHubHost = ip
                    getSharedPreferences("studiocam", Context.MODE_PRIVATE).edit().putString("hub_host", ip).apply()
                    hubStateLabel = hostName
                    refreshHubStatsPill()
                }
            }
        }
        intercom.onTransmitPacket = { pcm ->
            transport.sendIntercomPcm(pcm, targetCamId = 0, isDirector = false)
        }
        cameraEngine.onFaceMeta = { x, y, w, h, conf, pts ->
            transport.sendFaceMeta(x, y, w, h, conf, pts)
        }
        cameraEngine.onStats = { fps, kbps ->
            runOnUiThread {
                statsSuffix = "${cameraEngine.currentHeight}p•${fps}f•${kbps}k"
                refreshHubStatsPill()
            }
        }
        transport.onMediaClientConnected = { cameraEngine.requestSyncFrame() }
        transport.onConnectionStateChanged = { hubOk, mediaOk ->
            runOnUiThread {
                hubStateLabel = when {
                    hubOk && mediaOk -> "OBS LIVE"
                    hubOk -> "HUB OK"
                    currentHubHost.isBlank() -> "SCANNING..."
                    else -> currentHubHost
                }
                refreshHubStatsPill()
            }
        }
        transport.onConnectionLost = {
            runOnUiThread {
                tallyFrame.tallyState = "lost"
                tallyPill.text = "⚠ OBS LOST"
                tallyPill.background = pillBg("#B45309", "#FCD34D")
                tallyPill.setTextColor(Color.WHITE)
                lastTallyState = "lost"
            }
        }
        transport.onAuthError = { reason ->
            runOnUiThread {
                if (!authPromptVisible) {
                    authPromptVisible = true
                    showHubDialog(reason)
                }
            }
        }
        intercom.onHeadsetChanged = { hasEar ->
            refreshHeadsetBadge(hasEar)
            transport.sendTelemetry(readBatteryPct(), hasEar, "ifb_one_way", cameraEngine.videoPaused)
        }
        transport.onTallyChanged = { state, pgm, pvw, onAir ->
            runOnUiThread {
                tallyFrame.tallyState = state
                when (state) {
                    "program" -> {
                        val air = if (onAir) "ON AIR" else "LIVE"
                        tallyPill.text = "● $air • $pgm"
                        tallyPill.background = pillBg("#FF1E2D", "#FCA5A5")
                        tallyPill.setTextColor(Color.WHITE)
                    }
                    "preview" -> {
                        tallyPill.text = "◐ PVW • $pvw"
                        tallyPill.background = pillBg("#00E676", "#86EFAC")
                        tallyPill.setTextColor(Color.BLACK)
                    }
                    else -> {
                        tallyPill.text = "STANDBY"
                        tallyPill.background = pillBg("#D91C2230", "#475569")
                        tallyPill.setTextColor(Color.WHITE)
                    }
                }
                if (lastTallyState != "program" && state == "program") {
                    intercom.triggerTallyHaptic(true)
                }
                lastTallyState = state
            }
        }
        transport.onDirectorCue = { from, cue, _ ->
            if (cue.isNotEmpty()) {
                lastCue = cue
                runOnUiThread {
                    cueText.text = "$from: $cue"
                    cueBanner.visibility = View.VISIBLE
                    intercom.triggerTallyHaptic(false)
                }
            }
        }
        transport.onRemoteCamSet = { cmd -> cameraEngine.applyRemoteCommand(cmd) }
        transport.onIntercomPacket = { pkt -> intercom.receiveIntercomPacket(pkt) }
        transport.onRosterSync = { roster ->
            runOnUiThread { rebuildCustomSceneBar(roster) }
        }

        surfaceView.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(holder: SurfaceHolder) {
                surfaceReady = true
                if (hasPermissions()) cameraEngine.start(holder.surface)
            }
            override fun surfaceChanged(holder: SurfaceHolder, format: Int, w: Int, h: Int) {}
            override fun surfaceDestroyed(holder: SurfaceHolder) {
                surfaceReady = false
                cameraEngine.stop()
            }
        })

        intercom.start()
        transport.start(currentHubHost, currentHubPin)
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun rebuildCustomSceneBar(roster: JSONObject) {
        customSceneRow.removeAllViews()
        if (!roster.optBoolean("allowMobileSceneSwitch", false)) {
            hasScenesLoaded = false
            applyHudVisibility()
            return
        }
        val custom = roster.optJSONArray("customScenes")
        val fallback = roster.optJSONArray("scenes")
        val count = custom?.length() ?: 0
        val useFallback = (count == 0 && fallback != null && fallback.length() > 0)
        if (count == 0 && !useFallback) {
            hasScenesLoaded = false
            applyHudVisibility()
            return
        }

        hasScenesLoaded = true
        applyHudVisibility()
        val pgm = roster.optString("programScene", "")
        val pvw = roster.optString("previewScene", "")
        val studio = roster.optBoolean("studioMode", false)

        val total = if (useFallback) fallback!!.length() else count
        for (i in 0 until total) {
            val scene: String
            val label: String
            if (useFallback) {
                scene = fallback!!.getString(i)
                label = scene
            } else {
                val item = custom!!.getJSONObject(i)
                scene = item.optString("scene")
                label = item.optString("label", scene)
            }
            val isLive = (scene == pgm)
            val isPvw = (studio && scene == pvw && !isLive)

            val fill = when {
                isLive -> "#E6FF1E2D"
                isPvw -> "#E600E676"
                else -> "#161E2E"
            }
            val fg = if (isPvw) Color.BLACK else Color.WHITE
            val stroke = when {
                isLive -> "#FCA5A5"
                isPvw -> "#86EFAC"
                else -> "#334155"
            }
            val tag = when {
                isLive -> "● $label"
                isPvw -> "◐ $label"
                else -> label
            }

            val btn = makePillButton(tag, fill, fg, stroke, padH = 11, padV = 5)
            val gd = GestureDetector(this, object : GestureDetector.SimpleOnGestureListener() {
                override fun onDown(e: MotionEvent): Boolean = true
                override fun onSingleTapConfirmed(e: MotionEvent): Boolean {
                    transport.sendObsCommand("set_preview_scene", scene)
                    intercom.triggerTallyHaptic(false)
                    return true
                }
                override fun onDoubleTap(e: MotionEvent): Boolean {
                    intercom.triggerTallyHaptic(true)
                    transport.sendCustomSceneSwitch(scene)
                    return true
                }
            })
            btn.setOnTouchListener { _, ev -> gd.onTouchEvent(ev) }
            customSceneRow.addView(btn)
            customSceneRow.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        }
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent?): Boolean {
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN) {
            if (event?.repeatCount == 0) intercom.setPttActive(true)
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    override fun onKeyUp(keyCode: Int, event: KeyEvent?): Boolean {
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN) {
            intercom.setPttActive(false)
            return true
        }
        return super.onKeyUp(keyCode, event)
    }

    override fun onResume() {
        super.onResume()
        hideSystemBars()
        acquireKeepAwakeLocks()
        if (surfaceReady && hasPermissions() && surfaceView.holder.surface.isValid && !cameraEngine.videoPaused) {
            cameraEngine.start(surfaceView.holder.surface)
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            hideSystemBars()
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 100 && surfaceReady && hasPermissions() && surfaceView.holder.surface.isValid) {
            cameraEngine.start(surfaceView.holder.surface)
        }
    }

    private fun applyViewfinderLayout(containerW: Int, containerH: Int) {
        if (containerW <= 0 || containerH <= 0) return
        val scale = if (fillViewfinder) {
            maxOf(containerW / 16f, containerH / 9f)
        } else {
            minOf(containerW / 16f, containerH / 9f)
        }
        val targetW = (16f * scale).toInt()
        val targetH = (9f * scale).toInt()
        val cur = surfaceView.layoutParams
        if (cur == null || cur.width != targetW || cur.height != targetH) {
            surfaceView.layoutParams = FrameLayout.LayoutParams(targetW, targetH, Gravity.CENTER)
        }
    }

    private fun hideSystemBars() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val ctrl = WindowInsetsControllerCompat(window, window.decorView)
        ctrl.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        ctrl.hide(WindowInsetsCompat.Type.systemBars())
        @Suppress("DEPRECATION")
        window.decorView.systemUiVisibility = (
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or
                View.SYSTEM_UI_FLAG_FULLSCREEN or
                View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE or
                View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or
                View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            )
    }

    private fun hasPermissions(): Boolean =
        ContextCompat.checkSelfPermission(this, Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED

    private fun ensurePermissions() {
        if (!hasPermissions()) {
            ActivityCompat.requestPermissions(
                this,
                arrayOf(Manifest.permission.CAMERA, Manifest.permission.RECORD_AUDIO),
                100
            )
        }
    }

    override fun onDestroy() {
        super.onDestroy()
        releaseKeepAwakeLocks()
        cameraEngine.stop()
        intercom.stop()
        transport.stop()
    }
}
