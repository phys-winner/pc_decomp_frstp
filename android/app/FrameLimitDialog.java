package com.frostpunk.staticrecomp.probe;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.text.Editable;
import android.text.InputFilter;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import java.util.function.IntConsumer;

/** "Custom..." of the frame limit row: an exact limit in whole FPS. Answers once, on dismissal: the limit, or 0 when cancelled. */
final class FrameLimitDialog extends Dialog {
    private static final int TEXT=0xffe8eef2,PANEL=0xff182027,INVALID=0xffff8a80,REPEAT_MS=60;
    private final int minimum,maximum;
    private final EditText number;
    private final SeekBar slider;
    private final Button done;
    private int value,result;
    private boolean writing,keyboard;

    FrameLimitDialog(Activity activity,String title,String ok,String cancel,int minimum,int maximum,int current,IntConsumer answer){
        super(activity,android.R.style.Theme_Material_NoActionBar);
        this.minimum=minimum;this.maximum=maximum;
        float density=activity.getResources().getDisplayMetrics().density;
        int gap=Math.round(8*density),touch=Math.round(52*density);

        TextView heading=new TextView(getContext());heading.setTextSize(18);heading.setTextColor(TEXT);heading.setGravity(Gravity.CENTER);
        heading.setText(title+" ("+minimum+"\u2013"+maximum+" FPS)");
        // Holds the focus while the number field has none: no keyboard until the player asks for it.
        heading.setFocusableInTouchMode(true);heading.setDefaultFocusHighlightEnabled(false);

        number=new EditText(getContext());number.setSingleLine(true);number.setGravity(Gravity.CENTER);number.setTextSize(26);
        number.setTextColor(TEXT);number.setSelectAllOnFocus(true);number.setSaveEnabled(false);
        number.setInputType(InputType.TYPE_CLASS_NUMBER);number.setFilters(new InputFilter[]{new InputFilter.LengthFilter(4)});
        number.setImeOptions(EditorInfo.IME_ACTION_DONE|EditorInfo.IME_FLAG_NO_FULLSCREEN|EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        number.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);number.setContentDescription(title);
        LinearLayout row=new LinearLayout(getContext());row.setGravity(Gravity.CENTER_VERTICAL);
        row.addView(stepper("\u2212",-1),new LinearLayout.LayoutParams(0,touch,1));
        row.addView(number,new LinearLayout.LayoutParams(0,-2,2));
        row.addView(stepper("+",1),new LinearLayout.LayoutParams(0,touch,1));

        slider=new SeekBar(getContext());slider.setMin(minimum);slider.setMax(maximum);slider.setKeyProgressIncrement(1);
        slider.setContentDescription(title);

        Button back=button(cancel,16,android.R.attr.borderlessButtonStyle);back.setOnClickListener(view->cancel());
        done=button(ok,16,android.R.attr.borderlessButtonStyle);done.setOnClickListener(view->{result=value;dismiss();});
        LinearLayout buttons=new LinearLayout(getContext());
        buttons.addView(back,new LinearLayout.LayoutParams(0,touch,1));buttons.addView(done,new LinearLayout.LayoutParams(0,touch,1));

        LinearLayout panel=new LinearLayout(getContext());panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(2*gap,gap,2*gap,gap);
        GradientDrawable background=new GradientDrawable();background.setColor(PANEL);background.setCornerRadius(gap);panel.setBackground(background);
        panel.addView(heading,new LinearLayout.LayoutParams(-1,-2));panel.addView(row,new LinearLayout.LayoutParams(-1,-2));
        panel.addView(slider,new LinearLayout.LayoutParams(-1,touch));panel.addView(buttons,new LinearLayout.LayoutParams(-1,-2));
        int widest=Math.round(440*density); // or what a narrow split-screen window leaves between its insets
        ScrollView scroll=new ScrollView(getContext()){@Override protected void onMeasure(int width,int height){
            super.onMeasure(MeasureSpec.makeMeasureSpec(Math.min(widest,MeasureSpec.getSize(width)),MeasureSpec.EXACTLY),height);
        }};
        scroll.addView(panel);
        FrameLayout root=new FrameLayout(getContext());root.setForceDarkAllowed(false);
        root.addView(scroll,new FrameLayout.LayoutParams(-1,-2,Gravity.CENTER));
        setContentView(root);setCanceledOnTouchOutside(false);

        number.addTextChangedListener(new TextWatcher(){
            public void beforeTextChanged(CharSequence text,int start,int count,int after){}
            public void onTextChanged(CharSequence text,int start,int before,int count){}
            public void afterTextChanged(Editable text){if(!writing)typed(text.toString());}
        });
        number.setOnEditorActionListener((view,action,event)->{
            if(action!=EditorInfo.IME_ACTION_DONE&&action!=EditorInfo.IME_NULL)return false;
            hideKeyboard();heading.requestFocus();return true;
        });
        // A number left out of range becomes the nearest limit, an empty field the last one.
        number.setOnFocusChangeListener((view,focused)->{if(!focused)set(number.length()==0?value:number(number.getText().toString()));});
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
            public void onProgressChanged(SeekBar bar,int progress,boolean user){if(user)set(progress);}
            public void onStartTrackingTouch(SeekBar bar){hideKeyboard();}
            public void onStopTrackingTouch(SeekBar bar){}
        });
        root.setOnApplyWindowInsetsListener((view,insets)->{
            android.graphics.Insets safe=insets.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout()|WindowInsets.Type.ime());
            root.setPadding(safe.left,safe.top,safe.right,safe.bottom);
            boolean shown=insets.isVisible(WindowInsets.Type.ime());
            if(keyboard&&!shown)heading.requestFocus(); // closed with Back: the typed number is final
            keyboard=shown;slider.setVisibility(shown?View.GONE:View.VISIBLE); // room above the keyboard in landscape
            return insets;
        });
        // Before the window is shown: its renderer clears the old picture only if the window starts translucent.
        getWindow().setBackgroundDrawable(new ColorDrawable(0x99000000));
        getWindow().setDecorFitsSystemWindows(false);getWindow().setLayout(-1,-1);
        WindowManager.LayoutParams layout=getWindow().getAttributes();
        layout.layoutInDisplayCutoutMode=WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        getWindow().setAttributes(layout);
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING|
            WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN);
        setOnShowListener(dialog->{
            WindowInsetsController bars=getWindow().getInsetsController();
            if(bars!=null){
                bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                bars.hide(WindowInsets.Type.systemBars());
            }
            (heading.isInTouchMode()?heading:done).requestFocus();root.requestApplyInsets();
        });
        setOnDismissListener(dialog->answer.accept(result));
        set(current);
    }
    private Button button(String label,int size,int style){
        Button button=new Button(getContext(),null,style);
        button.setText(label);button.setTextSize(size);button.setAllCaps(false);button.setTextColor(TEXT);return button;
    }
    /** One step per tap; a held button repeats until the finger leaves it. */
    private Button stepper(String label,int step){
        Button button=button(label,28,android.R.attr.buttonStyle);
        Runnable repeat=new Runnable(){@Override public void run(){
            if(!button.isPressed()||!isShowing())return;
            set(value+step);button.postDelayed(this,REPEAT_MS);
        }};
        button.setOnClickListener(view->set(value+step));
        button.setOnLongClickListener(view->{repeat.run();return true;});
        return button;
    }
    private void set(int next){
        value=Math.max(minimum,Math.min(maximum,next));
        writing=true;number.setText(Integer.toString(value));number.setSelection(number.length());slider.setProgress(value);writing=false;
        valid(true);
    }
    private static int number(String text){
        try{return Integer.parseInt(text);}catch(NumberFormatException empty){return -1;}
    }
    private void typed(String text){
        int next=number(text);
        boolean inside=next>=minimum&&next<=maximum;
        if(inside){value=next;slider.setProgress(value);}
        valid(inside);
    }
    private void valid(boolean inside){
        number.setTextColor(inside?TEXT:INVALID);done.setEnabled(inside);done.setTextColor(inside?TEXT:Color.GRAY);
    }
    private void hideKeyboard(){getContext().getSystemService(InputMethodManager.class).hideSoftInputFromWindow(number.getWindowToken(),0);}
}
