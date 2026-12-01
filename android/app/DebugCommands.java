package com.frostpunk.staticrecomp.probe;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.text.Editable;
import android.text.TextWatcher;
import android.widget.ArrayAdapter;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.Toast;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Locale;

/** Original game commands; the native game thread owns all guest objects and execution. */
final class DebugCommands {
    private static native int nativeState();
    private static native String nativeCatalog();
    private static native boolean nativeExecute(String id,long epoch);
    private static native void nativeModal(boolean visible);
    private static native boolean nativeMenuAt(float x,float y);
    private static native void nativeHintShown(String text,long epoch);
    private final Activity activity;
    private final TouchControls controls;
    private final SharedPreferences preferences;
    private final HashMap<String,String> words=new HashMap<>();
    private final ArrayList<Entry> entries=new ArrayList<>();
    private AlertDialog current;
    private long epoch;
    private int lastState;
    private boolean incomplete,hintPending;

    private static final class Entry {
        String id,name;int state,kind;boolean safe;
    }
    DebugCommands(Activity activity,TouchControls controls){
        this.activity=activity;this.controls=controls;
        preferences=activity.getSharedPreferences("developer-menu",Context.MODE_PRIVATE);
    }
    private String word(String key){String value=words.get(key);return value==null?key:value;}
    boolean active(){return current!=null;}
    boolean menuAt(float x,float y){return !active()&&(lastState&3)==3&&nativeMenuAt(x,y);}
    void poll(){
        int state=nativeState();
        if((state&3)!=3){if(active())close();lastState=state;return;}
        if((lastState&3)!=3||entries.isEmpty())read();
        lastState=state;
        if(!hintPending&&!preferences.getBoolean("hold-menu-hint-v1-shown",false)&&!active()
                &&activity.hasWindowFocus()&&!activity.isFinishing()&&!activity.isDestroyed()&&words.containsKey("Hint")){
            final String text=word("Hint");final long shownEpoch=epoch;
            Toast hint=Toast.makeText(activity,text,Toast.LENGTH_LONG);hintPending=true;
            hint.addCallback(new Toast.Callback(){
                @Override public void onToastShown(){
                    preferences.edit().putBoolean("hold-menu-hint-v1-shown",true).apply();
                    nativeHintShown(text,shownEpoch);
                }
                @Override public void onToastHidden(){hintPending=false;}
            });
            hint.show();
        }
    }
    private boolean read(){
        String data=nativeCatalog();if(data==null||data.isEmpty())return false;
        String[] lines=data.split("\n");
        long nextEpoch;
        try{nextEpoch=Long.parseLong(lines[0]);}catch(RuntimeException bad){return false;}
        ArrayList<Entry> next=new ArrayList<>();HashMap<String,String> text=new HashMap<>();boolean truncated=false;
        try{
            for(int i=1;i<lines.length;++i){String[] cells=lines[i].split("\t",6);
                if(cells.length==3&&cells[0].equals("T"))text.put(cells[1],cells[2]);
                else if(cells.length==6&&cells[0].equals("C")){
                    Entry e=new Entry();e.id=cells[1];e.safe=cells[2].equals("1");e.state=Integer.parseInt(cells[3]);
                    e.kind=Integer.parseInt(cells[4]);e.name=cells[5];next.add(e);
                }else if(cells.length==2&&cells[0].equals("X"))truncated=!cells[1].equals("0");
            }
        }catch(RuntimeException bad){return false;}
        if(!text.containsKey("Title"))return false;
        epoch=nextEpoch;entries.clear();entries.addAll(next);words.clear();words.putAll(text);incomplete=truncated;return true;
    }
    private AlertDialog.Builder dialog(){return new AlertDialog.Builder(activity,android.R.style.Theme_Material_Dialog_Alert);}
    private void display(AlertDialog.Builder builder,Runnable back){
        if(current!=null){current.setOnDismissListener(null);current.dismiss();}
        AlertDialog next=builder.create();current=next;
        next.setOnCancelListener(d->{if(back==null)close();else back.run();});
        next.setOnDismissListener(d->{if(current==next){current=null;nativeModal(false);controls.cancel();((MainActivity)activity).developerClosed();}});
        nativeModal(true);next.show();
    }
    void show(){
        if(activity.isFinishing()||activity.isDestroyed()||(nativeState()&3)!=3||!read())return;
        controls.cancel();controls.hideKeyboard();root();
    }
    private void root(){
        display(dialog().setTitle(word("Title"))
            .setItems(new String[]{word("Safe"),word("Unsafe")},(d,i)->group(i==0))
            .setNegativeButton(word("Close"),(d,i)->close()),null);
    }
    private void group(boolean safe){
        ArrayList<Entry> selected=new ArrayList<>();for(Entry e:entries)if(e.safe==safe)selected.add(e);
        java.text.Collator alphabet=java.text.Collator.getInstance();
        selected.sort((a,b)->alphabet.compare(a.name,b.name));
        AlertDialog.Builder builder=dialog();LinearLayout box=new LinearLayout(builder.getContext());box.setOrientation(LinearLayout.VERTICAL);
        EditText search=new EditText(builder.getContext());search.setSingleLine(true);search.setHint(word("Search"));box.addView(search);
        ListView list=new ListView(builder.getContext());ArrayList<Entry> shown=new ArrayList<>(selected);
        ArrayAdapter<String> adapter=new ArrayAdapter<>(builder.getContext(),android.R.layout.simple_list_item_1,new ArrayList<>());
        Runnable update=()->{String query=search.getText().toString().toLowerCase(Locale.ROOT);shown.clear();adapter.clear();
            for(Entry e:selected)if((e.name+" "+e.id).toLowerCase(Locale.ROOT).contains(query)){
                shown.add(e);adapter.add(e.name+(e.kind==0?(e.state<2?"  ["+word(e.state==1?"On":"Off")+"]":e.state==3?"  ["+word("Applied")+"]":""):""));}
            adapter.notifyDataSetChanged();};
        list.setAdapter(adapter);update.run();
        search.addTextChangedListener(new TextWatcher(){public void beforeTextChanged(CharSequence s,int a,int c,int f){}public void onTextChanged(CharSequence s,int a,int b,int c){update.run();}public void afterTextChanged(Editable e){}});
        list.setOnItemClickListener((p,v,pos,id)->select(shown.get(pos),safe));
        box.addView(list,new LinearLayout.LayoutParams(-1,Math.round(activity.getResources().getDisplayMetrics().heightPixels*.55f)));
        builder.setTitle(word(safe?"Safe":"Unsafe")+(incomplete?" — "+word("Incomplete"):""))
            .setView(box).setNegativeButton(word("Back"),(d,i)->root())
            .setNeutralButton(word("Refresh"),(d,i)->{
                if(nativeExecute("refresh",epoch))controls.postDelayed(()->{if(active()&&read())group(safe);},400);
                root();
            });
        display(builder,this::root);
    }
    private void select(Entry e,boolean safe){
        if(e.kind==0&&e.state==3){group(safe);return;}
        if(!safe){display(dialog().setTitle(word("Confirm")).setMessage(e.name+"\n\n"+word("Warning"))
            .setPositiveButton(word("Execute"),(d,i)->execute(e))
            .setNegativeButton(word("Cancel"),(d,i)->group(false)),()->group(false));}
        else execute(e);
    }
    private void execute(Entry e){
        boolean accepted=nativeExecute(e.id,epoch);String feedback=word(accepted?"Queued":"Rejected");close();
        Toast.makeText(activity,feedback,Toast.LENGTH_LONG).show();
    }
    void close(){
        AlertDialog old=current;current=null;if(old!=null){old.setOnDismissListener(null);old.dismiss();}
        nativeModal(false);controls.cancel();((MainActivity)activity).developerClosed();
    }
}
