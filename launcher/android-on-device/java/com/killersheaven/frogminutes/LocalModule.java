package com.killersheaven.frogminutes;
import android.content.Context;
import android.net.Uri;
import java.io.*;
import java.nio.file.*;
import java.security.*;
import java.util.Locale;
final class LocalModule {
    // Populated only after two independent local builds give identical bytes.
    private static final long SIZE=1992184L;
    private static final String SHA="12FACAD853A9F31B1CFEE58BE8E694180A8CB869E57C8AEB5F114BEDFB9F6A8B";
    static File path(Context c) {return new File(c.getFilesDir(),"libfrog-local.so");}
    private static String hex(byte[] hash){StringBuilder b=new StringBuilder();for(byte x:hash)b.append(String.format(Locale.ROOT,"%02X",x&255));return b.toString();}
    static boolean verify(Context c){
        File p=path(c);
        if(!p.isFile()||p.length()!=SIZE||p.canWrite())return false;
        try(InputStream in=new FileInputStream(p)){
            MessageDigest d=MessageDigest.getInstance("SHA-256");byte[] b=new byte[65536];int n;
            while((n=in.read(b))!=-1)if(n>0)d.update(b,0,n);
            return SHA.equals(hex(d.digest()));
        }catch(Exception ignored){return false;}
    }
    static boolean acceptGenerated(Context c,File candidate)throws Exception{
        if(!candidate.isFile()||candidate.length()!=SIZE)return false;
        MessageDigest d=MessageDigest.getInstance("SHA-256");try(InputStream in=new FileInputStream(candidate)){byte[] b=new byte[65536];int n;while((n=in.read(b))!=-1)d.update(b,0,n);}
        if(!SHA.equals(hex(d.digest()))||!candidate.setReadOnly())return false;
        Files.move(candidate.toPath(),path(c).toPath(),StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);return verify(c);
    }
}
