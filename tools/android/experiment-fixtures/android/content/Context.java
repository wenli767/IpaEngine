package android.content;
import android.content.pm.ApplicationInfo;
import java.io.File;
import java.util.*;
public class Context {
    public static final int MODE_PRIVATE=0;
    public final File home;
    private final Map<String,Prefs> files = new HashMap<>();
    public Context(File h) { home=h; }
    public Context getApplicationContext() { return this; }
    public SharedPreferences getSharedPreferences(String name,int ignored) {
        if (!files.containsKey(name)) files.put(name,new Prefs());
        return files.get(name);
    }
    public ApplicationInfo getApplicationInfo() {
        ApplicationInfo info = new ApplicationInfo(); info.nativeLibraryDir = home.getPath(); return info;
    }
    public static final class Prefs implements SharedPreferences {
        final Map<String,Object> data = new HashMap<>();
        public boolean failNext;
        public int getInt(String k,int d) { Object v=data.get(k); return v==null?d:(Integer)v; }
        public String getString(String k,String d) { Object v=data.get(k); return v==null?d:(String)v; }
        public boolean getBoolean(String k,boolean d) { Object v=data.get(k); return v==null?d:(Boolean)v; }
        public Editor edit() { return new Editor() {
            final Map<String,Object> change=new HashMap<>();
            boolean clear;
            public Editor putInt(String k,int v){change.put(k,v);return this;}
            public Editor putString(String k,String v){change.put(k,v);return this;}
            public Editor putBoolean(String k,boolean v){change.put(k,v);return this;}
            public Editor remove(String k){change.put(k,null);return this;}
            public Editor clear(){clear=true;return this;}
            public boolean commit(){
                if(failNext){failNext=false;return false;}
                if(clear)data.clear();
                for(Map.Entry<String,Object> e:change.entrySet()){
                    if(e.getValue()==null)data.remove(e.getKey());else data.put(e.getKey(),e.getValue());
                }
                return true;
            }
        }; }
    }
}
