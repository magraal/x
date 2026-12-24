package dev.enforcer.shell;

import android.annotation.TargetApi;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.system.Os;
import android.system.OsConstants;
import android.util.Log;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.Date;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TreeMap;

public final class MainActivity extends Activity {

    private static final String TAG = "EnforcerShell";
    private static final int REQUEST_TREE = 1001;
    private static final String EXTRA_OPEN_URL = "enforcer_open_url";

    private TextView output;
    private File logDir;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        logDir = new File(getFilesDir(), "logs");
        if (!logDir.exists()) {
            logDir.mkdirs();
        }
        installCrashLogger();
        buildUi();
        output.setText(
            "Ready.\n" +
            "logDir=" + logDir.getAbsolutePath() + "\n" +
            "This shell ships no game code and no game assets.\n" +
            "Pick a game data folder you own, run the device probe, or write a crash logger self-test.\n"
        );
        handleOptionalExternalLink(getIntent());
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
        if (scheme == null ||
            !(scheme.equalsIgnoreCase("https") || scheme.equalsIgnoreCase("http")) ||
            uri.getHost() == null) {
            showReport(
                "external-link",
                "External download link",
                "rejected=" + trimmed + "\nreason=only http and https links with a host are allowed\n"
            );
            return;
        }
        try {
            Intent open = new Intent(Intent.ACTION_VIEW, uri);
            open.addCategory(Intent.CATEGORY_BROWSABLE);
            startActivity(open);
            showReport("external-link", "External download link", "opened=" + trimmed + "\n");
        } catch (Exception e) {
            showReport(
                "external-link",
                "External download link",
                "failed=" + trimmed + "\nerror=" + e + "\n"
            );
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

        TextView note = new TextView(this);
        note.setText(
            "Scope: launcher shell, SAF folder picker, crash logger, and native probe. " +
            "It does not run or include X-COM: Enforcer."
        );
        note.setTextSize(14);
        note.setPadding(0, 8, 0, 16);
        addFullWidth(root, note);

        Button pickButton = new Button(this);
        pickButton.setText("Pick game data folder (SAF)");
        pickButton.setOnClickListener(v -> pickGameFolder());
        addButton(root, pickButton);

        Button probeButton = new Button(this);
        probeButton.setText("Run device + renderer probe");
        probeButton.setOnClickListener(v -> runRuntimeProbe());
        addButton(root, probeButton);

        Button summaryButton = new Button(this);
        summaryButton.setText("Show crash log summary");
        summaryButton.setOnClickListener(v -> runCrashSummary());
        addButton(root, summaryButton);

        Button crashTestButton = new Button(this);
        crashTestButton.setText("Write crash logger self-test");
        crashTestButton.setOnClickListener(v -> runCrashSelfTest());
        addButton(root, crashTestButton);

        output = new TextView(this);
        output.setTypeface(Typeface.MONOSPACE);
        output.setTextSize(12);
        output.setTextIsSelectable(true);
        output.setTextColor(Color.rgb(20, 20, 20));
        output.setBackgroundColor(Color.rgb(245, 245, 245));
        output.setPadding(pad, pad, pad, pad);
        addFullWidth(root, output);

        scroll.addView(root);
        setContentView(scroll);
    }

    private void addButton(LinearLayout parent, Button button) {
        button.setAllCaps(false);
        button.setPadding(0, 8, 0, 8);
        addFullWidth(parent, button);
    }

    private void addFullWidth(LinearLayout parent, View view) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT
        );
        parent.addView(view, params);
    }

    private void pickGameFolder() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(
            Intent.FLAG_GRANT_READ_URI_PERMISSION |
            Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION
        );
        try {
            startActivityForResult(intent, REQUEST_TREE);
        } catch (Exception e) {
            showReport("saf-error", "SAF folder picker failed", "error=" + e + "\n");
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_TREE || resultCode != RESULT_OK || data == null) {
            return;
        }
        Uri tree = data.getData();
        if (tree == null) {
            showReport("saf-error", "SAF folder picker failed", "error=no tree URI returned\n");
            return;
        }

        String permission = "persistablePermission=granted\n";
        try {
            getContentResolver().takePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            permission = "persistablePermission=failed (" + e.getMessage() + ")\n";
        }

        String scan;
        try {
            scan = scanTree(tree);
        } catch (Throwable t) {
            scan = "scan failed: " + t + "\n";
        }
        showReport("saf-scan", "SAF folder scan", permission + scan);
    }

    private String scanTree(Uri tree) {
        StringBuilder out = new StringBuilder();
        out.append("tree=").append(tree).append('\n');

        String rootId = DocumentsContract.getTreeDocumentId(tree);
        String[] projection = {
            DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE,
            DocumentsContract.Document.COLUMN_SIZE
        };

        final int maxEntries = 5000;
        final int maxDepth = 6;
        int files = 0;
        int dirs = 0;
        int truncated = 0;
        long totalBytes = 0;
        boolean hasSystemDir = false;
        List<String> topLevel = new ArrayList<>();
        Map<String, Integer> extensionCounts = new HashMap<>();
        ArrayDeque<Node> queue = new ArrayDeque<>();
        queue.add(new Node(rootId, 0));

        while (!queue.isEmpty()) {
            Node node = queue.removeFirst();
            Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, node.id);
            try (Cursor cursor = getContentResolver().query(childrenUri, projection, null, null, null)) {
                if (cursor == null) {
                    out.append("query=null for ").append(node.id).append('\n');
                    continue;
                }
                int idIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DOCUMENT_ID);
                int nameIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DISPLAY_NAME);
                int mimeIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_MIME_TYPE);
                int sizeIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_SIZE);
                while (cursor.moveToNext()) {
                    if (files + dirs >= maxEntries) {
                        truncated++;
                        break;
                    }
                    String id = idIndex >= 0 ? cursor.getString(idIndex) : null;
                    String name = nameIndex >= 0 ? cursor.getString(nameIndex) : "";
                    String mime = mimeIndex >= 0 ? cursor.getString(mimeIndex) : "";
                    long size = (sizeIndex >= 0 && !cursor.isNull(sizeIndex)) ? cursor.getLong(sizeIndex) : -1;
                    boolean isDir = DocumentsContract.Document.MIME_TYPE_DIR.equals(mime);

                    if (node.depth == 0) {
                        topLevel.add(name + (isDir ? "/" : ""));
                    }
                    if (isDir) {
                        dirs++;
                        if (name != null && name.equalsIgnoreCase("System")) {
                            hasSystemDir = true;
                        }
                        if (id != null && node.depth + 1 <= maxDepth) {
                            queue.add(new Node(id, node.depth + 1));
                        }
                    } else {
                        files++;
                        if (size > 0) {
                            totalBytes += size;
                        }
                        extensionCounts.merge(extensionOf(name == null ? "" : name), 1, Integer::sum);
                    }
                }
            } catch (Exception e) {
                out.append("queryError=").append(e).append('\n');
            }
        }

        out.append("files=").append(files).append('\n');
        out.append("dirs=").append(dirs).append('\n');
        out.append("bytes=").append(totalBytes).append('\n');
        out.append("scanTruncated=").append(truncated > 0 ? "yes" : "no").append('\n');
        out.append("SystemFolderPresent=").append(hasSystemDir ? "yes" : "no").append('\n');
        out.append("topLevel=").append(String.join(", ", topLevel)).append('\n');
        out.append("extensions:\n");
        for (Map.Entry<String, Integer> entry : new TreeMap<>(extensionCounts).entrySet()) {
            out.append("  ").append(entry.getKey()).append('=').append(entry.getValue()).append('\n');
        }
        out.append(
            "note=PCGamingWiki lists <path-to-game>\\System\\XCom.ini and User.ini. " +
            "A System folder and .exe/.ini/.u/.utx files are expected, but this scan does not prove the game will run.\n"
        );
        return out.toString();
    }

    private static String extensionOf(String name) {
        int slash = name.lastIndexOf('/');
        int dot = name.lastIndexOf('.');
        if (dot <= slash + 1 || dot == name.length() - 1) {
            return "(none)";
        }
        return name.substring(dot + 1).toLowerCase(Locale.US);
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
            out.append("  unavailable on API < 30\n");
            return out.toString();
        }
        return collectExitInfoApi30(out);
    }

    @TargetApi(Build.VERSION_CODES.R)
    private String collectExitInfoApi30(StringBuilder out) {
        try {
            ActivityManager manager = getSystemService(ActivityManager.class);
            List<ApplicationExitInfo> items = manager.getHistoricalProcessExitReasons(getPackageName(), 0, 5);
            if (items == null || items.isEmpty()) {
                out.append("  none\n");
                return out.toString();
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
            (dir, name) -> name.startsWith("crash-") && name.endsWith(".txt")
        );
        StringBuilder report = new StringBuilder();
        report.append("internalLogDir=").append(logDir.getAbsolutePath()).append('\n');
        File external = getExternalFilesDir("logs");
        if (external != null) {
            report.append("externalLogDir=").append(external.getAbsolutePath()).append('\n');
        }
        report.append("crashFileCount=").append(crashFiles == null ? 0 : crashFiles.length).append('\n');
        if (crashFiles != null && crashFiles.length > 0) {
            Arrays.sort(crashFiles, Comparator.comparingLong(File::lastModified));
            int start = Math.max(0, crashFiles.length - 3);
            for (int i = start; i < crashFiles.length; i++) {
                report.append("  ").append(crashFiles[i].getName())
                    .append(" bytes=").append(crashFiles[i].length())
                    .append('\n');
            }
        }
        report.append(collectExitInfo());
        showReport("crash-summary", "Crash log summary", report.toString());
    }

    private void runCrashSelfTest() {
        try {
            File file = writeCrashFile(
                Thread.currentThread(),
                new IllegalStateException("crash logger self-test, the app did not crash")
            );
            showReport(
                "crash-selftest",
                "Crash logger self-test",
                "wrote=" + file.getAbsolutePath() + "\nthe app process is still running\n"
            );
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

        File external = getExternalFilesDir("logs");
        if (external != null) {
            if (!external.exists()) {
                external.mkdirs();
            }
            File externalFile = new File(external, prefix + "-" + stamp + ".txt");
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

    private static final class Node {
        final String id;
        final int depth;

        Node(String id, int depth) {
            this.id = id;
            this.depth = depth;
        }
    }
}
