package com.alexbatalov.falloutce;

import android.content.Context;
import android.os.SystemClock;
import android.system.Os;
import android.system.OsConstants;
import android.util.Log;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.*;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.*;

/** Local standalone modification. Only APK-pinned resources may enter content/. */
final class AssetInstaller {
    interface Progress { void show(String text); }
    private final Context context;
    private final Progress progress;
    private final long deadline = SystemClock.elapsedRealtime() + 120000;
    private final String run = UUID.randomUUID().toString();
    private int copied, reused;
    private final File root;
    AssetInstaller(Context context, Progress progress) throws IOException { this.context=context; this.progress=progress; root=context.getFilesDir().getCanonicalFile(); }
    private void budget() throws IOException { if (SystemClock.elapsedRealtime()>deadline) throw new IOException("Resource installation time budget exceeded"); }
    private static void require(boolean ok,String message) throws IOException { if (!ok) throw new IOException(message); }
    private static String hex(byte[] bytes) { StringBuilder out=new StringBuilder(); for(byte b:bytes) out.append(String.format(Locale.ROOT,"%02x",b & 255)); return out.toString(); }
    private String hash(File file) throws Exception {
        MessageDigest hash=MessageDigest.getInstance("SHA-256"); byte[] b=new byte[262144];
        try(InputStream in=new FileInputStream(file)) { int n; while((n=in.read(b))!=-1) { budget(); hash.update(b,0,n); } }
        return hex(hash.digest());
    }
    private static boolean exists(File f) { try { Os.lstat(f.getPath()); return true; } catch (Exception e) { return false; } }
    private static void directory(File f) throws Exception {
        require(f.getAbsoluteFile().equals(f.getCanonicalFile()),"Symlinked directory refused: "+f);
        if (!f.isDirectory()) require(f.mkdirs(),"Cannot create directory: "+f);
        require(OsConstants.S_ISDIR(Os.lstat(f.getPath()).st_mode),"Not a directory: "+f);
    }
    private static File safe(File base,String name) throws Exception {
        require(name.matches("[A-Za-z0-9_./-]+") && !name.startsWith("/") && !name.endsWith("/") && !name.contains("//"),"Unsafe resource name");
        for(String component:name.split("/")) require(!component.equals(".") && !component.equals(".."),"Traversal refused");
        File f=new File(base,name);
        require(f.getCanonicalPath().equals(f.getAbsolutePath()) && f.getPath().startsWith(base.getPath()+File.separator),"Resource symlink refused");
        return f;
    }
    private boolean valid(File f,JSONObject spec) throws Exception {
        if (!exists(f)) return false;
        require(OsConstants.S_ISREG(Os.lstat(f.getPath()).st_mode),"Nonregular resource refused");
        return f.length()==spec.getLong("bytes") && hash(f).equals(spec.getString("sha256"));
    }
    private void atomic(File file,byte[] bytes) throws Exception {
        File part=new File(file.getPath()+".part");
        require(!exists(part) || OsConstants.S_ISREG(Os.lstat(part.getPath()).st_mode),"Unsafe temporary file");
        try(FileOutputStream out=new FileOutputStream(part)) { out.write(bytes); out.getFD().sync(); }
        Os.rename(part.getPath(),file.getPath()); syncDirectory(file.getParentFile());
    }
    private static void syncDirectory(File directory) throws Exception {
        FileDescriptor fd=Os.open(directory.getPath(),OsConstants.O_RDONLY,0);
        try { require(OsConstants.S_ISDIR(Os.fstat(fd).st_mode),"Not a directory descriptor"); Os.fsync(fd); } finally { Os.close(fd); }
    }
    private void event(String phase,String content) throws Exception {
        JSONObject r=new JSONObject(); r.put("run_id",run);r.put("phase",phase);r.put("content_id",content);r.put("copied_files",copied);r.put("reused_files",reused);r.put("elapsed_realtime_ms",SystemClock.elapsedRealtime());
        Log.i("CEAssets",r.toString());
        File log=new File(root,"bootstrap-journal.jsonl");
        require(!exists(log) || OsConstants.S_ISREG(Os.lstat(log.getPath()).st_mode),"Journal symlink refused");
        try(FileOutputStream out=new FileOutputStream(log,true)) { out.write((r+"\n").getBytes(StandardCharsets.UTF_8));out.getFD().sync(); }
    }
    private static String readMarker(File marker) throws Exception {
        require(marker.length()<=128,"Oversized marker");
        byte[] bytes=new byte[(int)marker.length()];
        try(DataInputStream in=new DataInputStream(new FileInputStream(marker))) { in.readFully(bytes); }
        return new String(bytes,StandardCharsets.UTF_8).trim();
    }
    private byte[] manifestBytes() throws Exception {
        try(InputStream in=context.getAssets().open("fallout-content/asset-manifest.json"); ByteArrayOutputStream out=new ByteArrayOutputStream()) {
            byte[] b=new byte[8192];int n;while((n=in.read(b))!=-1) { require(out.size()+n<=1024*1024,"Oversized manifest");out.write(b,0,n); }return out.toByteArray();
        }
    }
    void install() throws Exception {
        directory(root);
        File lockFile=safe(root,"content.lock");
        try(RandomAccessFile lock=new RandomAccessFile(lockFile,"rw"); FileLock held=lock.getChannel().tryLock()) {
            require(held!=null,"Resource install already running");
            byte[] bytes=manifestBytes();String manifestHash=hex(MessageDigest.getInstance("SHA-256").digest(bytes));
            require(manifestHash.equals(BuildConfig.CE_MANIFEST_SHA256),"Manifest hash mismatch");
            JSONObject manifest=new JSONObject(new String(bytes,StandardCharsets.UTF_8));
            String id=manifest.getString("content_id");
            require(manifest.getInt("schema")==1 && id.equals(BuildConfig.CE_CONTENT_ID) && id.matches("[0-9a-f]{64}"),"Content identity mismatch");
            JSONArray files=manifest.getJSONArray("files"); require(files.length()>0 && files.length()<=5000,"Resource count invalid");
            long total=0;Set<String> names=new HashSet<>();Set<String> exactNames=new HashSet<>();
            for(int i=0;i<files.length();i++) {
                JSONObject spec=files.getJSONObject(i);String name=spec.getString("path");safe(root,name);
                require(names.add(name.toLowerCase(Locale.ROOT)),"Duplicate resource");exactNames.add(name);
                long size=spec.getLong("bytes");require(size>=0 && size<=2147483648L,"Invalid size");total+=size;
                require(spec.getString("sha256").matches("[0-9a-f]{64}"),"Invalid SHA256");
            }
            require(exactNames.contains("master.dat") && exactNames.contains("critter.dat") && total==manifest.getLong("total_bytes") && total<=2147483648L,"Incomplete resource manifest");
            File content=safe(root,"content");directory(content);
            File committed=safe(content,id),stage=safe(content,id+".pending");
            boolean already=committed.isDirectory();File destination=already?committed:stage;
            if(!already) { require(root.getUsableSpace()>total+268435456L,"Insufficient private storage");directory(stage); }
            event(already?"VERIFY_REUSE":"EXTRACTION_BEGIN",id);
            for(int i=0;i<files.length();i++) {
                budget();JSONObject spec=files.getJSONObject(i);String name=spec.getString("path");File f=safe(destination,name);
                if(valid(f,spec)) { reused++;continue; }
                require(!already,"Committed resource corrupted; preserved for diagnosis: "+name);
                directory(f.getParentFile());File part=safe(destination,name+".part");
                MessageDigest hash=MessageDigest.getInstance("SHA-256");long size=0;
                try(InputStream in=context.getAssets().open("fallout-content/"+name);FileOutputStream out=new FileOutputStream(part)) {
                    byte[] b=new byte[262144];int n;
                    while((n=in.read(b))!=-1) { budget();size+=n;require(size<=spec.getLong("bytes"),"Resource exceeds declared size");hash.update(b,0,n);out.write(b,0,n); }
                    out.getFD().sync();
                }
                require(size==spec.getLong("bytes") && hex(hash.digest()).equals(spec.getString("sha256")),"Resource hash mismatch: "+name);
                Os.rename(part.getPath(),f.getPath());syncDirectory(f.getParentFile());copied++;
                event("FILE_VERIFIED",id);
                final int percent=(i+1)*100/files.length();progress.show("Modified Fallout CE · private standalone prototype\nPreparing bundled resources: "+percent+"%");
            }
            File marker=safe(destination,"verified-manifest-sha256.txt");
            if(already) require(marker.isFile() && readMarker(marker).equals(manifestHash),"Commit marker mismatch");
            else {
                if(!marker.exists()) atomic(marker,(manifestHash+"\n").getBytes(StandardCharsets.UTF_8));
                for(int i=0;i<files.length();i++) Os.chmod(safe(stage,files.getJSONObject(i).getString("path")).getPath(),0444);
                Os.chmod(marker.getPath(),0444);
                // Parent directories sealed after all files and marker have been durably verified.
                List<File> dirs=new ArrayList<>();collectDirectories(stage,dirs);Collections.reverse(dirs);for(File dir:dirs) Os.chmod(dir.getPath(),0555);
                Os.rename(stage.getPath(),committed.getPath());syncDirectory(content);
            }
            File work=safe(root,"work");directory(work);directory(safe(work,"data"));
            for(int i=0;i<files.length();i++) {
                String name=files.getJSONObject(i).getString("path");if(!name.startsWith("data/"))continue;
                File link=new File(work,name);directory(link.getParentFile());String target=safe(committed,name).getPath();
                if(exists(link)) require(OsConstants.S_ISLNK(Os.lstat(link.getPath()).st_mode) && Os.readlink(link.getPath()).equals(target),"Writable resource link collision");
                else Os.symlink(target,link.getPath());
            }
            // Writable trees are ordinary directories; engine map/proto/save writes do not enter immutable content.
            for(String dir:new String[]{"data/MAPS","data/PROTO/CRITTERS","data/PROTO/ITEMS","data/SAVEGAME"})directory(safe(work,dir));
            File cfg=safe(work,"fallout.cfg");
            if(!cfg.exists()) atomic(cfg,("[system]\nmaster_dat="+new File(committed,"master.dat")+"\ncritter_dat="+new File(committed,"critter.dat")+"\nmaster_patches=data\ncritter_patches=data\nlanguage=english\nart_cache_size=32\nfree_space=20480\n[sound]\nmusic_path1=data/sound/music/\nmusic_path2=data/sound/music/\n").getBytes(StandardCharsets.UTF_8));
            File resolution=safe(work,"f1_res.ini");if(!resolution.exists())atomic(resolution,"[MAIN]\nSCR_WIDTH=640\nSCR_HEIGHT=480\nWINDOWED=0\n".getBytes(StandardCharsets.UTF_8));
            event(already?"CONTENT_REUSED":"CONTENT_COMMITTED",id);
            JSONObject receipt=new JSONObject();receipt.put("schema",1);receipt.put("run_id",run);receipt.put("content_id",id);receipt.put("manifest_sha256",manifestHash);receipt.put("files",files.length());receipt.put("bytes",total);receipt.put("copied_files",copied);receipt.put("reused_files",reused);receipt.put("work_path",work.getPath());receipt.put("status","RESOURCES_VERIFIED");
            atomic(safe(root,"bootstrap-receipt.json"),receipt.toString().getBytes(StandardCharsets.UTF_8));
        }
    }
    private static void collectDirectories(File dir,List<File> output) throws Exception {
        output.add(dir);File[] children=dir.listFiles();require(children!=null,"Cannot list content tree");
        for(File child:children) { int mode=Os.lstat(child.getPath()).st_mode;require(!OsConstants.S_ISLNK(mode),"Symlink in immutable content");if(OsConstants.S_ISDIR(mode))collectDirectories(child,output); }
    }
}
