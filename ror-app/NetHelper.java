/*
    This file is part of RoR Android (Android port of Rigs of Rods).
    Copyright 2025-2026 RoR Android Contributors

    RoR Android is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    RoR Android is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with RoR Android. If not, see <https://www.gnu.org/licenses/>.
*/

package org.rorandroid.drive;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.net.Uri;
import android.webkit.MimeTypeMap;
import android.os.Build;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.PopupWindow;
import android.widget.TextView;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.OutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.HashSet;

public class NetHelper {
    public static volatile long dlCurBytes = 0;
    public static volatile long dlTotalBytes = 0;

    private static final ArrayList<String> sQueue = new ArrayList<String>();
    private static PopupWindow sPopup = null;
    private static LinearLayout sBar = null;
    private static EditText sEdit = null;
    private static Button sBtnOk = null;
    private static Button sBtnCancel = null;
    private static int sCurReqId = 0;
    private static boolean sSuppressWatch = false;
    private static boolean sDismissInternal = false;

    private static void pushEvent(int reqId, boolean submit, String text) {
        synchronized (sQueue) {
            sQueue.add(reqId + ":" + (submit ? "1" : "0") + ":" + (text != null ? text : ""));
        }
    }

    public static String[] pollTextEvents() {
        synchronized (sQueue) {
            if (sQueue.isEmpty()) return null;
            String[] out = sQueue.toArray(new String[0]);
            sQueue.clear();
            return out;
        }
    }

    private static void ensurePopup(final Activity act) {
        if (sPopup != null) return;
        final float d = act.getResources().getDisplayMetrics().density;

        sBar = new LinearLayout(act);
        sBar.setOrientation(LinearLayout.HORIZONTAL);
        sBar.setGravity(Gravity.CENTER_VERTICAL);
        int bp = (int) (6 * d);
        sBar.setPadding(bp, bp, bp, bp);

        GradientDrawable barBg = new GradientDrawable();
        barBg.setColor(0xF5101824);
        barBg.setStroke((int) Math.max(2, 2.0f * d), 0xFF38B6FF);
        barBg.setCornerRadius(6 * d);
        sBar.setBackground(barBg);

        sEdit = new EditText(act);
        sEdit.setSingleLine(true);
        sEdit.setTextColor(Color.WHITE);
        sEdit.setHintTextColor(0xFF88A0B8);
        sEdit.setGravity(Gravity.CENTER_VERTICAL);
        sEdit.setPadding((int) (10 * d), (int) (4 * d), (int) (10 * d), (int) (4 * d));
        GradientDrawable edBg = new GradientDrawable();
        edBg.setColor(0xFF192434);
        edBg.setStroke((int) Math.max(1, 1.0f * d), 0xFF4C6B8A);
        edBg.setCornerRadius(4 * d);
        sEdit.setBackground(edBg);

        sEdit.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                if (!sSuppressWatch && sCurReqId == 6) {
                    pushEvent(6, false, s.toString());
                }
            }
        });

        sEdit.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            @Override
            public boolean onEditorAction(TextView v, int actionId, KeyEvent event) {
                if (actionId == EditorInfo.IME_ACTION_DONE ||
                    actionId == EditorInfo.IME_ACTION_SEARCH ||
                    actionId == EditorInfo.IME_ACTION_SEND ||
                    (event != null && event.getKeyCode() == KeyEvent.KEYCODE_ENTER && event.getAction() == KeyEvent.ACTION_DOWN)) {
                    if (sCurReqId > 0) {
                        pushEvent(sCurReqId, true, sEdit.getText().toString());
                        dismissPopupInternal(act);
                    }
                    return true;
                }
                return false;
            }
        });

        sBtnOk = new Button(act);
        sBtnOk.setText("OK");
        sBtnOk.setTextColor(Color.WHITE);
        sBtnOk.setAllCaps(false);
        sBtnOk.setPadding((int) (14 * d), 0, (int) (14 * d), 0);
        GradientDrawable okBg = new GradientDrawable();
        okBg.setColor(0xFF1F7A4C);
        okBg.setCornerRadius(4 * d);
        sBtnOk.setBackground(okBg);
        sBtnOk.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                if (sCurReqId > 0) {
                    pushEvent(sCurReqId, true, sEdit.getText().toString());
                    dismissPopupInternal(act);
                }
            }
        });

        sBtnCancel = new Button(act);
        sBtnCancel.setText("X");
        sBtnCancel.setTextColor(Color.WHITE);
        sBtnCancel.setPadding((int) (12 * d), 0, (int) (12 * d), 0);
        GradientDrawable cBg = new GradientDrawable();
        cBg.setColor(0xFF7A2828);
        cBg.setCornerRadius(4 * d);
        sBtnCancel.setBackground(cBg);
        sBtnCancel.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                pushEvent(0, true, "");
                dismissPopupInternal(act);
            }
        });

        LinearLayout.LayoutParams elp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1.0f);
        sBar.addView(sEdit, elp);
        LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
        blp.leftMargin = (int) (6 * d);
        sBar.addView(sBtnOk, blp);
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
        clp.leftMargin = (int) (6 * d);
        sBar.addView(sBtnCancel, clp);

        sPopup = new PopupWindow(sBar, 400, 80, true);
        sPopup.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        sPopup.setOutsideTouchable(true);
        sPopup.setInputMethodMode(PopupWindow.INPUT_METHOD_NEEDED);
        sPopup.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE |
                                WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
        sPopup.setOnDismissListener(new PopupWindow.OnDismissListener() {
            @Override
            public void onDismiss() {
                if (!sDismissInternal && sCurReqId != 0) {
                    sCurReqId = 0;
                    pushEvent(0, true, "");
                }
                sDismissInternal = false;
            }
        });
    }

    private static void dismissPopupInternal(Activity act) {
        if (sEdit != null) {
            InputMethodManager imm = (InputMethodManager) act.getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null) imm.hideSoftInputFromWindow(sEdit.getWindowToken(), 0);
        }
        sCurReqId = 0;
        if (sPopup != null && sPopup.isShowing()) {
            sDismissInternal = true;
            try { sPopup.dismiss(); } catch (Throwable ignored) {}
            sDismissInternal = false;
        }
    }

    public static void syncTextBar(final Activity act, final boolean visible,
                                   final int x, final int y, final int w, final int h,
                                   final int reqId, final String hint, final String text,
                                   final boolean forceSetText, final boolean focusNow,
                                   final boolean isPassword, final boolean numeric, final boolean showButtons) {
        if (act == null) return;
        act.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    ensurePopup(act);
                    if (!visible) {
                        dismissPopupInternal(act);
                        return;
                    }

                    final float d = act.getResources().getDisplayMetrics().density;
                    int pw = Math.max((int) (260 * d), w);
                    int ph = Math.max((int) (50 * d), h + (int) (10 * d));
                    boolean reqChanged = (sCurReqId != reqId);
                    sCurReqId = reqId;

                    sEdit.setTextSize(TypedValue.COMPLEX_UNIT_PX, Math.max(18.0f, ph * 0.42f));
                    sBtnOk.setTextSize(TypedValue.COMPLEX_UNIT_PX, Math.max(16.0f, ph * 0.34f));
                    sBtnCancel.setTextSize(TypedValue.COMPLEX_UNIT_PX, Math.max(16.0f, ph * 0.34f));
                    sBtnOk.setText(reqId == 7 ? "SEND" : (reqId == 6 ? "SEARCH" : "OK"));
                    sBtnOk.setVisibility(showButtons ? View.VISIBLE : View.GONE);
                    sBtnCancel.setVisibility(showButtons ? View.VISIBLE : View.GONE);

                    if (reqChanged || forceSetText || !sPopup.isShowing()) {
                        int itype = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
                        if (numeric) itype = InputType.TYPE_CLASS_NUMBER;
                        else if (isPassword) itype = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD;
                        sEdit.setInputType(itype);
                        sEdit.setImeOptions((reqId == 6 ? EditorInfo.IME_ACTION_SEARCH : EditorInfo.IME_ACTION_DONE)
                                | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
                        sEdit.setHint(hint != null ? hint : "");

                        sSuppressWatch = true;
                        String cur = text != null ? text : "";
                        sEdit.setText(cur);
                        sEdit.setSelection(cur.length());
                        sSuppressWatch = false;
                    }

                    View decor = act.getWindow() != null ? act.getWindow().getDecorView() : null;
                    if (decor == null || decor.getWindowToken() == null) return;

                    if (!sPopup.isShowing()) {
                        sPopup.setWidth(pw);
                        sPopup.setHeight(ph);
                        sPopup.showAtLocation(decor, Gravity.TOP | Gravity.LEFT, x, y);
                    } else {
                        sPopup.update(x, y, pw, ph);
                    }

                    if (focusNow) {
                        sEdit.post(new Runnable() {
                            @Override
                            public void run() {
                                sEdit.requestFocus();
                                InputMethodManager imm = (InputMethodManager) act.getSystemService(Context.INPUT_METHOD_SERVICE);
                                if (imm != null) imm.showSoftInput(sEdit, InputMethodManager.SHOW_IMPLICIT);
                            }
                        });
                    }
                } catch (Throwable ignored) {}
            }
        });
    }

    private static HttpURLConnection openFollowRedirects(String urlStr) throws Exception {
        String cur = urlStr;
        for (int hop = 0; hop < 8; hop++) {
            HttpURLConnection c = (HttpURLConnection) new URL(cur).openConnection();
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(15000);
            c.setReadTimeout(30000);
            c.setRequestProperty("User-Agent", "Rigs of Rods Client/2026.01");
            if (cur.contains("api.github.com")) c.setRequestProperty("Accept", "application/vnd.github+json");
            else if (cur.endsWith(".apk") || cur.contains(".apk?")) c.setRequestProperty("Accept-Encoding", "identity");
            int code = c.getResponseCode();
            if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
                String loc = c.getHeaderField("Location");
                c.disconnect();
                if (loc == null || loc.isEmpty()) throw new Exception("Empty redirect");
                cur = new URL(new URL(cur), loc).toString();
                continue;
            }
            if (code != 200) {
                c.disconnect();
                throw new Exception("HTTP " + code);
            }
            return c;
        }
        throw new Exception("Too many redirects");
    }

    public static String httpGet(String urlStr) {
        HttpURLConnection c = null;
        try {
            c = openFollowRedirects(urlStr);
            InputStream in = new BufferedInputStream(c.getInputStream());
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            int n;
            while ((n = in.read(buf)) >= 0) {
                if (n > 0) bos.write(buf, 0, n);
            }
            in.close();
            return "OK:" + bos.toString("UTF-8");
        } catch (Throwable e) {
            return "ERR:" + e.toString();
        } finally {
            if (c != null) c.disconnect();
        }
    }

    public static String downloadFile(String urlStr, String destPath) {
        dlCurBytes = 0;
        dlTotalBytes = 0;
        HttpURLConnection c = null;
        File part = new File(destPath + ".part");
        File dst = new File(destPath);
        try {
            if (dst.getParentFile() != null) dst.getParentFile().mkdirs();
            c = openFollowRedirects(urlStr);
            long len = c.getContentLengthLong();
            if (len > 0) dlTotalBytes = len;
            InputStream in = new BufferedInputStream(c.getInputStream());
            FileOutputStream fos = new FileOutputStream(part);
            byte[] buf = new byte[32768];
            long total = 0;
            int n;
            while ((n = in.read(buf)) >= 0) {
                if (n > 0) {
                    fos.write(buf, 0, n);
                    total += n;
                    dlCurBytes = total;
                }
            }
            fos.flush();
            fos.close();
            in.close();
            if (dst.exists()) dst.delete();
            if (!part.renameTo(dst)) throw new Exception("Rename failed");
            mirrorToSafIfPicked(dst);
            return "OK";
        } catch (Throwable e) {
            if (part.exists()) part.delete();
            return "ERR:" + e.toString();
        } finally {
            if (c != null) c.disconnect();
        }
    }



    private static final String PREFS_NAME = "ror_saf_prefs";
    private static final String KEY_TREE_URI = "saf_tree_uri";
    private static volatile boolean sSafChanged = false;
    private static volatile boolean sSafSyncing = false;
    private static volatile Activity sAct = null;

    public static void openSafFolder(final Activity act) {
        if (act == null) return;
        act.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                    i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION |
                               Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION |
                               Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
                    act.startActivityForResult(i, MainActivity.REQ_SAF_TREE);
                } catch (Throwable ignored) {}
            }
        });
    }

    public static boolean hasSafFolder(Activity act) {
        if (act == null) return false;
        sAct = act;
        SharedPreferences sp = act.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        String u = sp.getString(KEY_TREE_URI, "");
        return u != null && !u.isEmpty();
    }

    public static String getSafDirPath(Activity act) {
        if (act == null) return "";
        sAct = act;
        File base = act.getExternalFilesDir(null);
        if (base == null) base = act.getFilesDir();
        File d = new File(base, "saf_mods");
        if (!d.exists()) d.mkdirs();
        File wpLocal = new File(d, "wallpapers");
        if (!wpLocal.exists()) wpLocal.mkdirs();
        return d.getAbsolutePath();
    }

    public static boolean consumeSafChanged() {
        boolean v = sSafChanged;
        sSafChanged = false;
        return v;
    }

    public static void onSafTreePicked(final Activity act, final Uri treeUri, final int flags) {
        try {
            act.getContentResolver().takePersistableUriPermission(treeUri, flags & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION));
        } catch (Throwable ignored) {}
        act.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .edit().putString(KEY_TREE_URI, treeUri.toString()).apply();
        syncSafFolderAsync(act);
    }

    public static void syncSafFolderAsync(final Activity act) {
        if (act == null || sSafSyncing) return;
        final String uriStr = act.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).getString(KEY_TREE_URI, "");
        if (uriStr == null || uriStr.isEmpty()) return;
        sSafSyncing = true;
        new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    File dstRoot = new File(getSafDirPath(act));
                    Uri treeUri = Uri.parse(uriStr);
                    String rootDocId = DocumentsContract.getTreeDocumentId(treeUri);
                    HashSet<String> seen = new HashSet<String>();
                    syncTreeRecursive(act, treeUri, rootDocId, dstRoot, 0, seen);
                    pruneExtraFiles(dstRoot, seen);
                    sSafChanged = true;
                } catch (Throwable ignored) {
                } finally {
                    sSafSyncing = false;
                }
            }
        }).start();
    }

    private static String stripAccidentalBin(String name) {
        if (name == null) return "";
        String l = name.toLowerCase();
        if (l.endsWith(".zip.bin") || l.endsWith(".skinzip.bin") || l.endsWith(".truck.bin") ||
            l.endsWith(".car.bin") || l.endsWith(".terrn2.bin") || l.endsWith(".skin.bin")) {
            return name.substring(0, name.length() - 4);
        }
        return name;
    }

    private static String safMimeForName(String name) {
        String l = name.toLowerCase();
        if (l.endsWith(".zip") || l.endsWith(".skinzip")) return "application/zip";
        if (l.endsWith(".png")) return "image/png";
        if (l.endsWith(".jpg") || l.endsWith(".jpeg")) return "image/jpeg";
        if (l.endsWith(".wav")) return "audio/wav";
        if (l.endsWith(".ogg")) return "audio/ogg";
        if (l.endsWith(".truck") || l.endsWith(".car") || l.endsWith(".boat") ||
            l.endsWith(".airplane") || l.endsWith(".trailer") || l.endsWith(".load") ||
            l.endsWith(".train") || l.endsWith(".terrn2") || l.endsWith(".skin") ||
            l.endsWith(".addonpart") || l.endsWith(".tuneup") || l.endsWith(".material") ||
            l.endsWith(".soundscript") || l.endsWith(".otc") || l.endsWith(".tobj") ||
            l.endsWith(".odef") || l.endsWith(".cfg") || l.endsWith(".afl")) {
            return "text/plain";
        }
        int dot = l.lastIndexOf('.');
        if (dot >= 0 && dot + 1 < l.length()) {
            String mt = MimeTypeMap.getSingleton().getMimeTypeFromExtension(l.substring(dot + 1));
            if (mt != null && !mt.isEmpty()) return mt;
        }
        return "application/octet-stream";
    }

    private static boolean isSupportedSafFile(String name) {
        String l = stripAccidentalBin(name).toLowerCase();
        return l.endsWith(".zip") || l.endsWith(".skinzip") || l.endsWith(".truck") || l.endsWith(".car") ||
               l.endsWith(".boat") || l.endsWith(".airplane") || l.endsWith(".trailer") ||
               l.endsWith(".load") || l.endsWith(".train") || l.endsWith(".terrn2") ||
               l.endsWith(".skin") || l.endsWith(".addonpart") || l.endsWith(".tuneup") ||
               l.endsWith(".dds") || l.endsWith(".png") || l.endsWith(".jpg") || l.endsWith(".jpeg") ||
               l.endsWith(".mesh") || l.endsWith(".material") || l.endsWith(".soundscript") ||
               l.endsWith(".otc") || l.endsWith(".tobj") || l.endsWith(".odef") || l.endsWith(".cfg") ||
               l.endsWith(".raw") || l.endsWith(".afl") || l.endsWith(".wav") || l.endsWith(".ogg");
    }

    private static void syncTreeRecursive(Activity act, Uri treeUri, String docId, File dstDir, int depth, HashSet<String> seen) {
        if (depth > 3) return;
        if (!dstDir.exists()) dstDir.mkdirs();
        if (depth == 0) {
            try {
                if (findSafChild(act, treeUri, docId, "wallpapers", true) == null) {
                    Uri ru = DocumentsContract.buildDocumentUriUsingTree(treeUri, docId);
                    DocumentsContract.createDocument(act.getContentResolver(), ru, DocumentsContract.Document.MIME_TYPE_DIR, "wallpapers");
                }
            } catch (Throwable ignored) {}
            File wpDst = new File(dstDir, "wallpapers");
            if (!wpDst.exists()) wpDst.mkdirs();
        }
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, docId);
        Cursor c = null;
        try {
            c = act.getContentResolver().query(childrenUri, new String[]{
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE,
                DocumentsContract.Document.COLUMN_SIZE,
                DocumentsContract.Document.COLUMN_LAST_MODIFIED
            }, null, null, null);
            if (c == null) return;
            while (c.moveToNext()) {
                String cId = c.getString(0);
                String name = c.getString(1);
                String mime = c.getString(2);
                long size = c.getLong(3);
                long mtime = c.getLong(4);
                if (name == null || name.isEmpty() || name.contains("..")) continue;
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    syncTreeRecursive(act, treeUri, cId, new File(dstDir, name), depth + 1, seen);
                } else if (isSupportedSafFile(name)) {
                    File dst = new File(dstDir, stripAccidentalBin(name));
                    seen.add(dst.getAbsolutePath());
                    if (dst.exists() && size > 0 && dst.length() == size && dst.lastModified() >= mtime) continue;
                    Uri docUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, cId);
                    File tmp = new File(dstDir, name + ".part");
                    InputStream in = null;
                    FileOutputStream fos = null;
                    try {
                        in = act.getContentResolver().openInputStream(docUri);
                        if (in != null) {
                            fos = new FileOutputStream(tmp);
                            byte[] buf = new byte[32768];
                            int n;
                            while ((n = in.read(buf)) >= 0) {
                                if (n > 0) fos.write(buf, 0, n);
                            }
                            fos.flush();
                            fos.close(); fos = null;
                            in.close(); in = null;
                            if (dst.exists()) dst.delete();
                            if (tmp.renameTo(dst) && mtime > 0) dst.setLastModified(mtime);
                        }
                    } catch (Throwable ignored) {
                        if (tmp.exists()) tmp.delete();
                    } finally {
                        try { if (fos != null) fos.close(); } catch (Throwable ignored) {}
                        try { if (in != null) in.close(); } catch (Throwable ignored) {}
                    }
                }
            }
        } catch (Throwable ignored) {
        } finally {
            if (c != null) try { c.close(); } catch (Throwable ignored) {}
        }
    }

    private static void pruneExtraFiles(File dir, HashSet<String> seen) {
        if (dir.getName().equalsIgnoreCase("wallpapers")) return;
        File[] list = dir.listFiles();
        if (list == null) return;
        for (File f : list) {
            if (f.isDirectory()) pruneExtraFiles(f, seen);
            else if (!seen.contains(f.getAbsolutePath())) f.delete();
        }
    }


    private static String findSafChild(Activity act, Uri treeUri, String parentDocId, String name, boolean wantDir) {
        Cursor c = null;
        try {
            Uri cu = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, parentDocId);
            c = act.getContentResolver().query(cu, new String[]{
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE
            }, null, null, null);
            if (c != null) {
                while (c.moveToNext()) {
                    String cid = c.getString(0), dn = c.getString(1), mt = c.getString(2);
                    boolean isDir = DocumentsContract.Document.MIME_TYPE_DIR.equals(mt);
                    if (dn != null && dn.equalsIgnoreCase(name) && isDir == wantDir) return cid;
                }
            }
        } catch (Throwable ignored) {
        } finally { if (c != null) try { c.close(); } catch (Throwable ignored) {} }
        return null;
    }

    private static void mirrorToSafIfPicked(File src) {
        Activity act = sAct;
        if (act == null || src == null || !src.exists()) return;
        String name = src.getName();
        File parFile = src.getParentFile();
        String parName = parFile != null ? parFile.getName().toLowerCase() : "";
        if ("_cache".equals(parName) || !isSupportedSafFile(name) || name.endsWith(".apk")) return;
        String uriStr = act.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).getString(KEY_TREE_URI, "");
        if (uriStr == null || uriStr.isEmpty()) return;
        try {
            Uri treeUri = Uri.parse(uriStr);
            String rootId = DocumentsContract.getTreeDocumentId(treeUri);
            String targetDocId = rootId;
            boolean isTerrain = "terrains".equals(parName);
            String rootLow = rootId.toLowerCase();
            if (isTerrain && !rootLow.endsWith("/terrains") && !rootLow.endsWith(":terrains")) {
                String subId = findSafChild(act, treeUri, rootId, "terrains", true);
                if (subId == null) {
                    Uri ru = DocumentsContract.buildDocumentUriUsingTree(treeUri, rootId);
                    Uri cu = DocumentsContract.createDocument(act.getContentResolver(), ru, DocumentsContract.Document.MIME_TYPE_DIR, "terrains");
                    if (cu != null) subId = DocumentsContract.getDocumentId(cu);
                }
                if (subId != null) targetDocId = subId;
            } else if (!isTerrain && !rootLow.endsWith("/vehicles") && !rootLow.endsWith(":vehicles") && !rootLow.endsWith("/mods") && !rootLow.endsWith(":mods")) {
                String subId = findSafChild(act, treeUri, rootId, "vehicles", true);
                if (subId == null) subId = findSafChild(act, treeUri, rootId, "mods", true);
                if (subId == null) {
                    Uri ru = DocumentsContract.buildDocumentUriUsingTree(treeUri, rootId);
                    Uri cu = DocumentsContract.createDocument(act.getContentResolver(), ru, DocumentsContract.Document.MIME_TYPE_DIR, "vehicles");
                    if (cu != null) subId = DocumentsContract.getDocumentId(cu);
                }
                if (subId != null) targetDocId = subId;
            }
            String oldId = findSafChild(act, treeUri, targetDocId, name, false);
            if (oldId != null) {
                try { DocumentsContract.deleteDocument(act.getContentResolver(), DocumentsContract.buildDocumentUriUsingTree(treeUri, oldId)); } catch (Throwable ignored) {}
            }
            String oldBinId = findSafChild(act, treeUri, targetDocId, name + ".bin", false);
            if (oldBinId != null) {
                try { DocumentsContract.deleteDocument(act.getContentResolver(), DocumentsContract.buildDocumentUriUsingTree(treeUri, oldBinId)); } catch (Throwable ignored) {}
            }
            Uri parentUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, targetDocId);
            Uri dstUri = DocumentsContract.createDocument(act.getContentResolver(), parentUri, safMimeForName(name), name);
            if (dstUri != null) {
                Cursor dc = null;
                try {
                    dc = act.getContentResolver().query(dstUri, new String[]{DocumentsContract.Document.COLUMN_DISPLAY_NAME}, null, null, null);
                    if (dc != null && dc.moveToFirst()) {
                        String actualName = dc.getString(0);
                        if (actualName != null && !actualName.equals(name)) {
                            Uri renamed = DocumentsContract.renameDocument(act.getContentResolver(), dstUri, name);
                            if (renamed != null) dstUri = renamed;
                        }
                    }
                } catch (Throwable ignored) {
                } finally {
                    if (dc != null) dc.close();
                }
            }
            if (dstUri != null) {
                OutputStream os = act.getContentResolver().openOutputStream(dstUri);
                FileInputStream fis = new FileInputStream(src);
                if (os != null) {
                    byte[] buf = new byte[32768]; int n;
                    while ((n = fis.read(buf)) >= 0) if (n > 0) os.write(buf, 0, n);
                    os.flush(); os.close();
                }
                fis.close();
            }
        } catch (Throwable ignored) {}
    }

    public static String getUpdateCacheDir(Activity act) {
        if (act == null) return "";
        File d = act.getExternalCacheDir();
        if (d == null) d = act.getCacheDir();
        return d != null ? d.getAbsolutePath() : "";
    }

    public static String installApk(final Activity act, final String path) {
        if (act == null || path == null || path.isEmpty()) return "ERR:No path";
        try {
            File src = new File(path);
            if (!src.exists()) return "ERR:File missing";
            if (Build.VERSION.SDK_INT >= 26) {
                if (!act.getPackageManager().canRequestPackageInstalls()) {
                    Intent p = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                            Uri.parse("package:" + act.getPackageName()));
                    p.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    act.startActivity(p);
                    return "PERM";
                }
            }
            Uri apkUri = (Build.VERSION.SDK_INT >= 24)
                ? Uri.parse("content://" + act.getPackageName() + ".apkprovider/" + src.getName())
                : Uri.fromFile(src);
            Intent intent = new Intent(Intent.ACTION_VIEW);
            intent.setDataAndType(apkUri, "application/vnd.android.package-archive");
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_GRANT_READ_URI_PERMISSION);
            if (intent.resolveActivity(act.getPackageManager()) == null) return "ERR:No package installer";
            act.startActivity(intent);
            return "OK";
        } catch (Throwable e) {
            return "ERR:" + e.toString();
        }
    }

    public static void openUrl(final Activity act, final String url) {
        if (act == null || url == null || url.isEmpty()) return;
        act.runOnUiThread(new Runnable() {
            @Override public void run() {
                try {
                    Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
                    i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    act.startActivity(i);
                } catch (Throwable ignored) {}
            }
        });
    }

    public static void openSafPicker(Activity act) { openSafFolder(act); }

    public static long getCurBytes() { return dlCurBytes; }
    public static long getTotalBytes() { return dlTotalBytes; }
}
