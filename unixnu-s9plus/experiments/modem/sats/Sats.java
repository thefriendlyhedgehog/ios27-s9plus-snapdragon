import android.location.*; import android.os.*; import android.content.Context;
// How many satellites Lineage's GNSS lists and hears, and how strongly. Never prints a position.
public class Sats {
  static long t0, last; static float top; static int most;
  static void say(String s){System.out.println((System.currentTimeMillis()-t0)/1000+" s: "+s); System.out.flush();}
  public static void main(String[] a) throws Exception {
    if(a.length>1){Class<?> os=Class.forName("android.system.Os"); os.getMethod("setgid",int.class).invoke(null,1000); os.getMethod("setuid",int.class).invoke(null,1000);} t0=System.currentTimeMillis(); Looper.prepareMainLooper();
    Context sys=android.app.ActivityThread.systemMain().getSystemContext();
    Context c=a.length>1?sys:sys.createPackageContext("com.android.shell",0);
    final LocationManager m=(LocationManager)c.getSystemService("location"); Handler h=new Handler(Looper.getMainLooper());
    say("gps provider enabled "+m.isProviderEnabled("gps"));
    m.registerGnssStatusCallback(new GnssStatus.Callback(){
      public void onStarted(){say("engine started");} public void onStopped(){say("engine stopped");}
      public void onFirstFix(int t){say("first fix after "+t/1000+" s");}
      public void onSatelliteStatusChanged(GnssStatus s){int n=s.getSatelliteCount(),heard=0,used=0; float best=0;
        for(int i=0;i<n;i++){float x=s.getCn0DbHz(i); if(x>0)heard++; if(x>best)best=x; if(s.usedInFix(i))used++;}
        if(best>top)top=best; if(heard>most)most=heard; long now=System.currentTimeMillis(); if(now-last>=10000){last=now; say(n+" listed, "+heard+" heard, strongest "+best+" dB-Hz, "+used+" used");}}},h);
    final LocationListener l=new LocationListener(){boolean once; public void onLocationChanged(Location x){if(!once){once=true; say("a fix arrived (position not printed); most heard "+most+", strongest "+top+" dB-Hz"); System.exit(0);}}};
    m.requestLocationUpdates("gps",1000,0,l,Looper.getMainLooper());
    h.postDelayed(new Runnable(){public void run(){m.removeUpdates(l); say("done: most heard "+most+", strongest "+top+" dB-Hz"); System.exit(0);}},Long.parseLong(a[0])*1000);
    Looper.loop();
  }
}
