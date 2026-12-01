package com.frostpunk.staticrecomp.probe;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.text.Editable;
import android.text.InputFilter;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import java.util.function.Consumer;

/** Android owns composition and draggable selection; the original editor receives complete states. */
final class TextInputDialog extends Dialog {
    static native boolean nativeEnabled();
    private static native String[] nativeSnapshot();
    private static native boolean nativeReplace(long token,String text,int start,int end,boolean commit);
    private final long token;
    private final String original;
    private final CursorEditor editor;
    private boolean ready,finished,closing;
    private final Runnable echo=()->apply(false);

    static TextInputDialog create(Activity activity,Runnable closed,Consumer<Float> viewport){
        String[] state=nativeSnapshot();
        if(state==null||state.length!=6||state[0]==null||state[1]==null||state[2]==null)return null;
        return new TextInputDialog(activity,state,closed,viewport);
    }

    private final class CursorEditor extends EditText {
        CursorEditor(android.content.Context context){super(context);}
        @Override protected void onSelectionChanged(int start,int end){
            super.onSelectionChanged(start,end);
            if(ready&&!finished){removeCallbacks(echo);post(echo);}
        }
        @Override public boolean onKeyPreIme(int key,KeyEvent event){
            if(key==KeyEvent.KEYCODE_BACK){if(event.getAction()==KeyEvent.ACTION_UP)cancel();return true;}
            return super.onKeyPreIme(key,event);
        }
    }

    private TextInputDialog(Activity activity,String[] state,Runnable closed,Consumer<Float> viewport){
        super(activity,android.R.style.Theme_Material_NoActionBar);
        token=Long.parseLong(state[0]);original=state[2];
        int padding=Math.round(12*activity.getResources().getDisplayMetrics().density);
        FrameLayout root=new FrameLayout(getContext());root.setForceDarkAllowed(false);
        LinearLayout content=new LinearLayout(getContext());content.setOrientation(LinearLayout.HORIZONTAL);
        content.setGravity(Gravity.CENTER_VERTICAL);content.setBackgroundColor(0xff182027);
        content.setPadding(padding,padding/2,padding,padding/2);
        content.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        content.setImportantForContentCapture(View.IMPORTANT_FOR_CONTENT_CAPTURE_NO_EXCLUDE_DESCENDANTS);
        editor=new CursorEditor(getContext());editor.setSingleLine(true);editor.setTextSize(20);
        editor.setTextColor(Color.WHITE);editor.setHintTextColor(0xffaab8c2);
        editor.setHint(label(state[3],"Enter text"));
        editor.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        editor.setImeOptions(EditorInfo.IME_ACTION_DONE|EditorInfo.IME_FLAG_NO_FULLSCREEN|
            EditorInfo.IME_FLAG_NO_EXTRACT_UI|EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        editor.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        editor.setSaveEnabled(false);editor.setFilters(new InputFilter[]{new InputFilter.LengthFilter(Integer.parseInt(state[1]))});
        editor.setText(original);editor.setSelection(editor.length());
        content.addView(editor,new LinearLayout.LayoutParams(0,-2,1));
        Button cancel=new Button(getContext()),done=new Button(getContext());
        cancel.setText(label(state[4],"Cancel"));done.setText(label(state[5],"OK"));
        content.addView(cancel);content.addView(done);
        root.addView(content,new FrameLayout.LayoutParams(-1,-2,Gravity.BOTTOM));setContentView(root);
        setCanceledOnTouchOutside(false);
        editor.addTextChangedListener(new TextWatcher(){
            public void beforeTextChanged(CharSequence text,int start,int count,int after){}
            public void onTextChanged(CharSequence text,int start,int before,int count){}
            public void afterTextChanged(Editable text){
                if(ready&&!finished){editor.removeCallbacks(echo);apply(false);}
            }
        });
        done.setOnClickListener(view->commit());cancel.setOnClickListener(view->cancel());
        editor.setOnEditorActionListener((view,action,event)->{
            if(action==EditorInfo.IME_ACTION_DONE||(event!=null&&event.getKeyCode()==KeyEvent.KEYCODE_ENTER)){
                if(event==null||event.getAction()==KeyEvent.ACTION_DOWN)commit();return true;
            }
            return false;
        });
        // Explicit IME margins also work with Android 15+ enforced edge-to-edge windows.
        root.setOnApplyWindowInsetsListener((view,insets)->{
            android.graphics.Insets safe=insets.getInsetsIgnoringVisibility(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
            int bottom=Math.max(safe.bottom,insets.getInsets(WindowInsets.Type.ime()).bottom);
            FrameLayout.LayoutParams layout=(FrameLayout.LayoutParams)content.getLayoutParams();
            layout.leftMargin=safe.left;layout.rightMargin=safe.right;layout.bottomMargin=bottom;
            content.setLayoutParams(layout);
            int height=activity.getWindow().getDecorView().getHeight();
            viewport.accept(height>0?Math.max(0,Math.min(1,1-(bottom+content.getHeight())/(float)height)):1);
            return insets;
        });
        setOnDismissListener(dialog->{
            editor.removeCallbacks(echo);ready=false;
            activity.getSystemService(InputMethodManager.class).hideSoftInputFromWindow(editor.getWindowToken(),0);
            viewport.accept(1f);closed.run();
        });
        setOnShowListener(dialog->{
            getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND|WindowManager.LayoutParams.FLAG_FULLSCREEN);
            getWindow().setDecorFitsSystemWindows(false);getWindow().setLayout(-1,-1);
            WindowManager.LayoutParams layout=getWindow().getAttributes();
            layout.layoutInDisplayCutoutMode=WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
            getWindow().setAttributes(layout);
            getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING|
                WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE);
            if(android.os.Build.VERSION.SDK_INT>=33)getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                android.window.OnBackInvokedDispatcher.PRIORITY_OVERLAY,this::cancel);
            ready=true;editor.requestFocus();editor.requestApplyInsets();
            editor.post(()->{if(isShowing())activity.getSystemService(InputMethodManager.class).showSoftInput(editor,InputMethodManager.SHOW_IMPLICIT);});
        });
    }
    private static String label(String localized,String fallback){
        return localized==null||localized.isEmpty()?fallback:localized;
    }
    private boolean apply(boolean commit){
        if(finished)return false;
        return nativeReplace(token,editor.getText().toString(),Math.max(0,editor.getSelectionStart()),Math.max(0,editor.getSelectionEnd()),commit);
    }
    private void commit(){
        editor.removeCallbacks(echo);
        if(apply(true)){finished=true;hideIme();super.dismiss();}
    }
    private void hideIme(){getContext().getSystemService(InputMethodManager.class).hideSoftInputFromWindow(editor.getWindowToken(),0);}
    @Override public void cancel(){
        if(closing)return;closing=true;editor.removeCallbacks(echo);
        if(!finished)nativeReplace(token,original,original.length(),original.length(),false);
        finished=true;hideIme();super.cancel();
    }
    @Override public void dismiss(){if(finished)super.dismiss();else cancel();}
}
