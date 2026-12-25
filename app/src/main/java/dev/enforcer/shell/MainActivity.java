package dev.enforcer.shell;

import android.annotation.TargetApi;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.system.Os;
import android.system.OsConstants;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.Date;
import java.util.List;
import java.util.Locale;

public final class MainActivity extends Activity {

    private static final String TAG = "EnforcerShell";
    private static final int REQUEST_TREE = 1001;
    private static final String EXTRA_OPEN_URL = "enforcer_open_url";

    private TextView output;
    private TextView stateLine;
    private File logDir;
    private LauncherStateMachine stateMachine;
    private TouchLayoutStore touchStore;
    private TouchControlsOverlay touchOverlay;
    private LogInputBridge inputBridge;
    private SafInventoryScanner scanner;
    private final List<Uri> lastGameTrees = new ArrayList<>();
    private EditText mapNameField;
    private LauncherState lastState = LauncherState.NO_FOLDER;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        logDir = new File(getFilesDir(), "logs");
        if (!logDir.exists()) {
            logDir.mkdirs();
        }
        installCrashLogger();

        stateMachine = new LauncherStateMachine();
        scanner = new SafInventoryScanner(this);
        touchStore = new TouchLayoutStore(this);
        inputBridge = new LogInputBridge(this::appendLine);
        touchOverlay = new TouchControlsOverlay(this, touchStore, inputBridge);

        buildUi();
        stateMachine.addListener((state, reason) ->
            runOnUiThread(() -> updateState(state, reason))
        );
        stateMachine.reset();
        appendLine("Scope: launcher shell, SAF scanner, touch bridge, crash logger, native probe, " +
            "a native 3D level explorer (world BSP + original textures, fly camera), and a native " +
            "play mode over the retail map data (walking with collision, blaster, map enemies, " +
            "pickups). Play mode is a clean-room reimplementation, not the original game logic.");
        handleOptionalExternalLink(getIntent());
    }

    private void appendLine(String line) {
        runOnUiThread(() -> output.append(line + "\n"));
    }

    private void updateState(LauncherState state, String reason) {
        lastState = state;
        stateLine.setText("state=" + state.name() + "\nreason=" + reason);
        Log.i(TAG, "state=" + state.name() + " reason=" + reason);
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        handleOptionalExternalLink(intent);
    }

    private void handleOptionalExternalLink(Intent intent) {
        if (intent == null || !Intent.ACTION_MAIN.equals(intent.getAction())) {
            return;
        }
        String link = intent.getStringExtra(EXTRA_OPEN_URL);
        if (link == null || link.trim().isEmpty()) {
            return;
        }
        String trimmed = link.trim();
        Uri uri = Uri.parse(trimmed);
        String scheme = uri.getScheme();
        if (scheme == null || !(scheme.equalsIgnoreCase("https") || scheme.equalsIgnoreCase("http"))
                || uri.getHost() == null) {
            showReport("external-link", "External download link",
                "rejected=" + trimmed + "\nreason=only http and https links with a host are allowed\n");
            return;
        }
        try {
            Intent open = new Intent(Intent.ACTION_VIEW, uri);
            open.addCategory(Intent.CATEGORY_BROWSABLE);
            startActivity(open);
            showReport("external-link", "External download link", "opened=" + trimmed + "\n");
        } catch (Exception e) {
            showReport("external-link", "External download link",
                "failed=" + trimmed + "\nerror=" + e + "\n");
        }
    }

    private void installCrashLogger() {
        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, throwable) -> {
            try {
                writeCrashFile(thread, throwable);
            } catch (Throwable ignored) {
                Log.e(TAG, "Crash logger failed", ignored);
            }
            if (previous != null) {
                previous.uncaughtException(thread, throwable);
            } else {
                android.os.Process.killProcess(android.os.Process.myPid());
                System.exit(10);
            }
        });
    }

    private void buildUi() {
        FrameLayout frame = new FrameLayout(this);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        root.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("Enforcer Shell");
        title.setTextSize(22);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        addFullWidth(root, title);

        stateLine = new TextView(this);
        stateLine.setTypeface(Typeface.MONOSPACE);
        stateLine.setTextSize(12);
        stateLine.setPadding(0, 8, 0, 8);
        addFullWidth(root, stateLine);

        LinearLayout mapRow = new LinearLayout(this);
        mapRow.setOrientation(LinearLayout.HORIZONTAL);
        TextView mapLabel = new TextView(this);
        mapLabel.setText("Map name: ");
        mapRow.addView(mapLabel);
        mapNameField = new EditText(this);
        mapNameField.setText("Map00");
        mapNameField.setSingleLine(true);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        mapRow.addView(mapNameField, lp);
        addFullWidth(root, mapRow);

        addButton(root, "Pick a game data folder (adds to list; pick whole folder or Maps/Textures/System separately)", v -> pickGameFolder());
        addButton(root, "Clear picked folders", v -> { lastGameTrees.clear(); appendLine("pickedFolders=cleared"); });
        addButton(root, "Run device + renderer probe", v -> runRuntimeProbe());
        addButton(root, "Show crash log summary", v -> runCrashSummary());
        addButton(root, "Write crash logger self-test", v -> runCrashSelfTest());
        addButton(root, "Toggle touch controls", v -> toggleTouchOverlay());
        addButton(root, "Edit touch layout", v -> toggleTouchEdit());
        addButton(root, "Reset touch layout", v -> resetTouchLayout());
        addButton(root, "PLAY Map00 (retro FPS mode)", v -> openPlay());
        addButton(root, "Explore Map00 (fly camera only)", v -> openExplorer());

        output = new TextView(this);
        output.setTypeface(Typeface.MONOSPACE);
        output.setTextSize(12);
        output.setTextIsSelectable(true);
        output.setTextColor(Color.rgb(20, 20, 20));
        output.setBackgroundColor(Color.rgb(245, 245, 245));
        output.setPadding(pad, pad, pad, pad);
        addFullWidth(root, output);

        scroll.addView(root);
        frame.addView(scroll, new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        touchOverlay.setVisibility(View.GONE);
        frame.addView(touchOverlay, new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        setContentView(frame);
    }

    private void addButton(LinearLayout parent, String text, View.OnClickListener click) {
        Button button = new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setOnClickListener(click);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        parent.addView(button, params);
    }

    private void addFullWidth(LinearLayout parent, View view) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        parent.addView(view, params);
    }

    private void toggleTouchOverlay() {
        boolean show = touchOverlay.getVisibility() != View.VISIBLE;
        touchOverlay.setVisibility(show ? View.VISIBLE : View.GONE);
        if (!show) {
            touchOverlay.setEditMode(false);
            stateMachine.reset();
        }
        appendLine("touchControls=" + (show ? "shown" : "hidden") + " snapshot=" + inputBridge.snapshot());
    }

    private void toggleTouchEdit() {
        if (touchOverlay.getVisibility() != View.VISIBLE) {
            touchOverlay.setVisibility(View.VISIBLE);
        }
        boolean edit = !touchOverlay.isEditMode();
        touchOverlay.setEditMode(edit);
        appendLine("touchEdit=" + (edit ? "on (drag to move, corner handle to resize, double tap to change opacity)"
            : "off"));
    }

    private void resetTouchLayout() {
        touchStore.resetAll(TouchControlsOverlay.allIdsStatic());
        touchOverlay.reloadLayout();
        appendLine("touchLayout=reset to defaults");
    }

    private void openExplorer() {
        launchLevel(false);
    }

    private void openPlay() {
        launchLevel(true);
    }

    private void launchLevel(boolean play) {
        final String tag = play ? "play" : "explorer";
        if (lastGameTrees.isEmpty() || lastState == LauncherState.NO_FOLDER) {
            appendLine(tag + "=blocked: pick at least one game data folder first (SAF)");
            return;
        }
        if (lastState == LauncherState.SCANNING) {
            appendLine(tag + "=blocked: scan is still running; wait for it to finish");
            return;
        }
        String map = (mapNameField == null) ? "" : mapNameField.getText().toString().trim();
        if (map.isEmpty()) {
            map = "Map00";
        }
        StringBuilder trees = new StringBuilder();
        for (Uri u : lastGameTrees) {
            if (trees.length() > 0) trees.append('\n');
            trees.append(u.toString());
        }
        Intent intent = new Intent(this, ExplorerActivity.class);
        intent.putExtra(ExplorerActivity.EXTRA_TREE, trees.toString());
        intent.putExtra(ExplorerActivity.EXTRA_MAP, map);
        intent.putExtra(ExplorerActivity.EXTRA_PLAY, play);
        startActivity(intent);
        appendLine(play
            ? "play=opened " + map + ": native play mode (walk, shoot Aliens, pick up items)"
            : "explorer=opened " + map + " (first-person fly camera over the retail map)");
    }

    private void pickGameFolder() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
            | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQUEST_TREE);
        } catch (Exception e) {
            stateMachine.onScanFailed(e.toString());
            showReport("saf-error", "SAF folder picker failed", "error=" + e + "\n");
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_TREE) {
            return;
        }
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            stateMachine.onScanFailed("picker cancelled or returned no tree");
            return;
        }
        final Uri tree = data.getData();
        if (!lastGameTrees.contains(tree)) {
            lastGameTrees.add(tree);
        }
        String permission = "persistablePermission=granted\n";
        try {
            getContentResolver().takePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            permission = "persistablePermission=failed (" + e.getMessage() + ")\n";
        }
        stateMachine.onFolderPicked(tree.toString());
        appendLine("pickedFolders=" + lastGameTrees.size() + " (latest=" + tree + ")");
        final String permissionLine = permission;

        new Thread(() -> {
            try {
                SafInventoryScanner.Result result = scanner.scan(tree, 5000, 6);
                File internal = scanner.writeInventory(logDir, result.getJson());
                File externalDir = getExternalFilesDir("logs");
                final File external = externalDir != null ? scanner.writeInventory(externalDir, result.getJson()) : null;
                final String mirror = external != null ? "savedExternal=" + external.getAbsolutePath() + "\n" : "";
                stateMachine.onScanFinished(result.getVerdict());
                runOnUiThread(() -> showReport("re-inventory", "SAF inventory",
                    permissionLine + result.getSummary()
                        + "savedInternal=" + internal.getAbsolutePath() + "\n" + mirror));
            } catch (Throwable t) {
                stateMachine.onScanFailed(t.toString());
                runOnUiThread(() -> showReport("re-inventory-error", "SAF inventory failed",
                    permissionLine + "tree=" + tree + "\nerror=" + t + "\n"));
            }
        }, "enforcer-saf-scan").start();
    }

    private void runRuntimeProbe() {
        StringBuilder report = new StringBuilder();
        report.append("device=").append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append('\n');
        report.append("androidRelease=").append(Build.VERSION.RELEASE).append('\n');
        report.append("androidApi=").append(Build.VERSION.SDK_INT).append('\n');
        report.append("supportedAbis=").append(String.join(", ", Build.SUPPORTED_ABIS)).append('\n');
        report.append("supported32BitAbis=").append(String.join(", ", Build.SUPPORTED_32_BIT_ABIS)).append('\n');
        report.append("supported64BitAbis=").append(String.join(", ", Build.SUPPORTED_64_BIT_ABIS)).append('\n');
        report.append("javaPageSizeBytes=").append(javaPageSize()).append('\n');
        report.append("nativeAbi=").append(callNative("abi")).append('\n');
        report.append("nativeRenderer=").append(callNative("renderer")).append('\n');
        report.append("nativeVulkan=").append(callNative("vulkan")).append('\n');
        report.append("translationApps=")
            .append("com.termux=").append(packageState("com.termux"))
            .append(", com.termux.x11=").append(packageState("com.termux.x11"))
            .append(", com.termux.api=").append(packageState("com.termux.api"))
            .append(", com.winlator=").append(packageState("com.winlator"))
            .append('\n');
        report.append(collectExitInfo());
        showReport("runtime-probe", "Device + renderer probe", report.toString());
    }

    private String javaPageSize() {
        try {
            return String.valueOf(Os.sysconf(OsConstants._SC_PAGESIZE));
        } catch (Throwable t) {
            return "unavailable (" + t + ")";
        }
    }

    private String callNative(String which) {
        try {
            if ("abi".equals(which)) {
                return NativeProbe.abiInfo();
            }
            if ("renderer".equals(which)) {
                return NativeProbe.rendererProbe();
            }
            if ("vulkan".equals(which)) {
                return NativeProbe.vulkanProbe();
            }
            return "unknown probe";
        } catch (Throwable t) {
            return "FAILED " + t.getClass().getSimpleName() + ": " + t.getMessage();
        }
    }

    private String packageState(String packageName) {
        try {
            getPackageManager().getPackageInfo(packageName, 0);
            return "installed";
        } catch (PackageManager.NameNotFoundException e) {
            return "not-installed";
        } catch (Throwable t) {
            return "unknown(" + t.getClass().getSimpleName() + ")";
        }
    }

    private String collectExitInfo() {
        StringBuilder out = new StringBuilder("recentExitInfo:\n");
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            return out.append("  unavailable on API < 30\n").toString();
        }
        return collectExitInfoApi30(out);
    }

    @TargetApi(Build.VERSION_CODES.R)
    private String collectExitInfoApi30(StringBuilder out) {
        try {
            ActivityManager manager = getSystemService(ActivityManager.class);
            List<ApplicationExitInfo> items = manager.getHistoricalProcessExitReasons(getPackageName(), 0, 5);
            if (items == null || items.isEmpty()) {
                return out.append("  none\n").toString();
            }
            for (ApplicationExitInfo item : items) {
                out.append("  time=").append(item.getTimestamp())
                    .append(" reason=").append(item.getReason())
                    .append(" process=").append(item.getProcessName())
                    .append('\n');
            }
        } catch (Throwable t) {
            out.append("  error=").append(t).append('\n');
        }
        return out.toString();
    }

    private void runCrashSummary() {
        File[] crashFiles = logDir.listFiles(
            (dir, name) -> name.startsWith("crash-") && name.endsWith(".txt"));
        StringBuilder report = new StringBuilder();
        report.append("internalLogDir=").append(logDir.getAbsolutePath()).append('\n');
        File external = getExternalFilesDir("logs");
        if (external != null) {
            report.append("externalLogDir=").append(external.getAbsolutePath()).append('\n');
        }
        report.append("crashFileCount=").append(crashFiles == null ? 0 : crashFiles.length).append('\n');
        if (crashFiles != null && crashFiles.length > 0) {
            Arrays.sort(crashFiles, Comparator.comparingLong(File::lastModified));
            for (int i = Math.max(0, crashFiles.length - 3); i < crashFiles.length; i++) {
                report.append("  ").append(crashFiles[i].getName())
                    .append(" bytes=").append(crashFiles[i].length()).append('\n');
            }
        }
        report.append(collectExitInfo());
        showReport("crash-summary", "Crash log summary", report.toString());
    }

    private void runCrashSelfTest() {
        try {
            File file = writeCrashFile(Thread.currentThread(),
                new IllegalStateException("crash logger self-test, the app did not crash"));
            showReport("crash-selftest", "Crash logger self-test",
                "wrote=" + file.getAbsolutePath() + "\nthe app process is still running\n");
        } catch (Throwable t) {
            showReport("crash-selftest", "Crash logger self-test failed", "error=" + t + "\n");
        }
    }

    private File writeCrashFile(Thread thread, Throwable throwable) {
        String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss-SSS", Locale.US).format(new Date());
        File file = new File(logDir, "crash-" + stamp + ".txt");
        StringWriter text = new StringWriter();
        PrintWriter writer = new PrintWriter(text);
        writer.println("timestamp=" + new Date());
        writer.println("thread=" + thread.getName());
        writer.println("device=" + Build.MANUFACTURER + " " + Build.MODEL);
        writer.println("androidApi=" + Build.VERSION.SDK_INT);
        writer.println("supportedAbis=" + String.join(", ", Build.SUPPORTED_ABIS));
        throwable.printStackTrace(writer);
        writer.flush();
        writeFile(file, text.toString());
        Log.e(TAG, "crash file " + file.getAbsolutePath(), throwable);
        return file;
    }

    private void showReport(String prefix, String title, String body) {
        String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(new Date());
        File internal = new File(logDir, prefix + "-" + stamp + ".txt");
        writeFile(internal, body);
        StringBuilder detail = new StringBuilder(body);
        detail.append("\nsavedInternal=").append(internal.getAbsolutePath()).append('\n');
        File externalDir = getExternalFilesDir("logs");
        if (externalDir != null) {
            if (!externalDir.exists()) {
                externalDir.mkdirs();
            }
            File externalFile = new File(externalDir, prefix + "-" + stamp + ".txt");
            writeFile(externalFile, body);
            detail.append("savedExternal=").append(externalFile.getAbsolutePath()).append('\n');
        }
        String block = "== " + title + " ==\n" + detail + "\n";
        output.append(block);
        Log.i(TAG, "report " + prefix + "\n" + block);
    }

    private static void writeFile(File file, String text) {
        try (FileOutputStream out = new FileOutputStream(file)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
            out.flush();
            out.getFD().sync();
        } catch (Exception e) {
            Log.e(TAG, "Cannot write " + file, e);
        }
    }
}
