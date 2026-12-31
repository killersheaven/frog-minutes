package com.killersheaven.frogminutes;
import android.content.Context;
import android.net.Uri;
import java.io.*;
import java.nio.file.*;
import java.security.*;
import java.util.Locale;
final class LocalModule {
    // Populated only after two independent local builds give identical bytes.
    private static final long SIZE=1877584L;
    private static final String SHA="E41D0CE20ACFDCB153DED85E0A7A6D18AEAAE1D6EFBECBF9F3D4EC296F4F24EA";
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
    static boolean importUri(Context c,Uri uri)throws Exception{
        File temp=File.createTempFile("local-module-", ".tmp",c.getFilesDir());
        try{
            long count=0; MessageDigest digest=MessageDigest.getInstance("SHA-256");
            try(InputStream in=c.getContentResolver().openInputStream(uri);FileOutputStream out=new FileOutputStream(temp)){
                if(in==null||!temp.setReadOnly())return false;
                byte[] b=new byte[65536];int n;
                while((n=in.read(b))!=-1){if(n==0)continue;if(count>SIZE-n)return false;out.write(b,0,n);digest.update(b,0,n);count+=n;}
                out.getFD().sync();
            }
            if(count!=SIZE||!SHA.equals(hex(digest.digest())))return false;
            Files.move(temp.toPath(),path(c).toPath(),StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
            return verify(c);
        }finally{if(temp.exists())temp.delete();}
    }
}

