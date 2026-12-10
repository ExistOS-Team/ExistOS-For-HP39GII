
#include <stdlib.h>
// #include <iostream>  // Commented out to avoid conflict with iostream_sub.h

#include "filesystem/fatfs/ff.h"
#include "applications/user/khicas/kcasporing_gl.h"


#define GIAC_HISTORY_SIZE 2
#define GIAC_HISTORY_MAX_TAILLE 32

// //#include "keyboard.h"
#include "../Libs/src/khicas/iostream_sub.h"
#include "giac.h"
#include "gen.h"

#include "sys_llapi.h"

using namespace giac;
// using namespace std;  // Commented out to avoid conflict

extern giac::context * contextptr;
extern bool esc_flag;

volatile bool interrupted = false;
volatile bool ctrl_c = false;

//, esc_flag = false;

namespace giac{

unsigned int rtc_get_tick_ms()
{
    return ll_get_time_ms();
}

stdostream cout;

}
#if 0
void do_run(const char * s,gen & g,gen & ge){
  if (!contextptr)
    contextptr=new giac::context;
  int S=strlen(s);
  char buf[S+1];
  buf[S]=0;
  for (int i=0;i<S;++i){
    char c=s[i];
    if (c==0x1e || c==char(0x9c))
      buf[i]='\n';
    else {
      if (c==0x0d)
	buf[i]=' ';
      else
	buf[i]=c;
    }
  }
  g=gen(buf,contextptr);
  cout << (g.print(contextptr).c_str()) << endl; //return ;
  giac::freeze=false;
  execution_in_progress = 1;
  giac::set_abort();
  ge=eval(equaltosto(g,contextptr),1,contextptr);
  giac::clear_abort();
  execution_in_progress = 0;
  if (esc_flag || ctrl_c){
    while (confirm("Interrupted","F1/F6: ok",true)==-1)
      ; // insure ON has been removed from keyboard buffer
    ge=string2gen("Interrupted",false);
    // memory full?
    if (!kbd_interrupted){
      // clear turtle, display msg
      turtle_stack()=vector<logo_turtle>(1,logo_turtle());
      while (confirm((lang?"Memoire remplie!":"Memory full"),"Purge variable",true)==-1)
	;
    /*
      gen g=select_var(contextptr);
      if (g.type==_IDNT)
	_purge(g,contextptr);
      else 
	_restart(0,contextptr);
*/
    }
  }
  cout << "Done" << endl;
  //Console_Output("Done"); return ;
  esc_flag=0;
  ctrl_c=false;
  giac::kbd_interrupted=interrupted=false;
}  

void run(const char * s,int do_logo_graph_eqw){
  if (strlen(s)>=2 && (s[0]=='#' ||
		       (s[0]=='/' && (s[1]=='/' || s[1]=='*'))
		       ))
    return;
  gen g,ge;
  do_run(s,g,ge);
  if (giac::freeze){
    giac::freeze=false;
    //DefineStatusMessage((char*)lang?"Taper sur une touche":"Screen freezed. Press any key.", 1, 0, 0);
    //DisplayStatusArea();
    //int keyflag = GetSetupSetting( (unsigned int)0x14);
    unsigned int key;
    //ck_getkey(&key);
  }
  int t=giac::taille(g,GIAC_HISTORY_MAX_TAILLE);  
  int te=giac::taille(ge,GIAC_HISTORY_MAX_TAILLE);
  bool do_tex=false;
  if (t<GIAC_HISTORY_MAX_TAILLE && te<GIAC_HISTORY_MAX_TAILLE){
    giac::vecteur &vin=history_in(contextptr);
    giac::vecteur &vout=history_out(contextptr);
    if (vin.size()>GIAC_HISTORY_SIZE)
      vin.erase(vin.begin());
    vin.push_back(g);
    if (vout.size()>GIAC_HISTORY_SIZE)
      vout.erase(vout.begin());
    vout.push_back(ge);
  }
  //check_do_graph(ge,do_logo_graph_eqw);
  string s_;
  if (ge.type==giac::_STRNG)
    s_='"'+*ge._STRNGptr+'"';
  else {
    if (te>256)
      s_="Object too large";
    else {
      if (ge.is_symb_of_sommet(giac::at_pnt) || (ge.type==giac::_VECT && !ge._VECTptr->empty() && ge._VECTptr->back().is_symb_of_sommet(giac::at_pnt)))
	s_="Graphic object";
      else {
	//do_tex=ge.type==giac::_SYMB && has_op(ge,*giac::at_inv);
	// tex support has been disabled!
	s_=ge.print(contextptr);
	// translate to tex? set do_tex to true
      }
    }
  }
  if (s_.size()>512)
    s_=s_.substr(0,509)+"...";

  cout << s_ << endl;
  
  //char* edit_line = (char*)Console_GetEditLine();
  //Console_Output((const unsigned char*)s_.c_str());

  //return ge; 
}
 



void tstdo_run(const char *s, gen &g, gen &ge)
{
	if (!contextptr)
		contextptr = new giac::context;
	int S = strlen(s);
	char buf[S + 1];
	buf[S] = 0;
	for (int i = 0; i < S; ++i)
	{
		char c = s[i];
		if (c == 0x1e || c == char(0x9c))
			buf[i] = '\n';
		else
		{
			if (c == 0x0d)
				buf[i] = ' ';
			else
				buf[i] = c;
		}
	}
	g = gen(buf, contextptr);
	cout << (g.print(contextptr).c_str()) << endl; // return ;
	giac::freeze = false;
	execution_in_progress = 1;

	// giac::set_abort();
	ge = eval(equaltosto(g, contextptr), 1, contextptr);
	// giac::clear_abort();

	execution_in_progress = 0;

	if (esc_flag || ctrl_c)
	{
		while (confirm("Interrupted", "F1/F6: ok", true) == -1)
			; // insure ON has been removed from keyboard buffer
		ge = string2gen("Interrupted", false);
		// memory full?
		if (!kbd_interrupted)
		{
			// clear turtle, display msg
			turtle_stack() = vector<logo_turtle>(1, logo_turtle());
			while (confirm(("Memory full"), "Purge variable", true) == -1)
				;
			/*
			  gen g=select_var(contextptr);
			  if (g.type==_IDNT)
			_purge(g,contextptr);
			  else
			_restart(0,contextptr);
		*/
		}
	}

	cout << "Done" << endl;
	// Console_Output("Done"); return ;

	esc_flag = 0;
	ctrl_c = false;
	giac::kbd_interrupted = interrupted = 0;
}

void tstrun(const char *s)
{
	if (strlen(s) >= 2 && (s[0] == '#' ||
						   (s[0] == '/' && (s[1] == '/' || s[1] == '*'))))
		return;
	gen g, ge;
	tstdo_run(s, g, ge);
	if (giac::freeze)
	{
		giac::freeze = false;
		// DefineStatusMessage((char*)lang?"Taper sur une touche":"Screen freezed. Press any key.", 1, 0, 0);
		// DisplayStatusArea();
		// int keyflag = GetSetupSetting( (unsigned int)0x14);
		unsigned int key;
		// ck_getkey(&key);
	}

	/*
	int t=giac::taille(g,GIAC_HISTORY_MAX_TAILLE);
	int te=giac::taille(ge,GIAC_HISTORY_MAX_TAILLE);
	bool do_tex=false;
	if (t<GIAC_HISTORY_MAX_TAILLE && te<GIAC_HISTORY_MAX_TAILLE){
	  giac::vecteur &vin=history_in(contextptr);
	  giac::vecteur &vout=history_out(contextptr);
	  if (vin.size()>GIAC_HISTORY_SIZE)
		vin.erase(vin.begin());
	  vin.push_back(g);
	  if (vout.size()>GIAC_HISTORY_SIZE)
		vout.erase(vout.begin());
	  vout.push_back(ge);
	}*/

	string s_;
	if (ge.type == giac::_STRNG)
		s_ = '"' + *ge._STRNGptr + '"';
	else
	{
		// if (te>256)
		//   s_="Object too large";
		// else {

		if (ge.is_symb_of_sommet(giac::at_pnt) || (ge.type == giac::_VECT && !ge._VECTptr->empty() && ge._VECTptr->back().is_symb_of_sommet(giac::at_pnt)))
			s_ = "Graphic object";
		else
		{
			// do_tex=ge.type==giac::_SYMB && has_op(ge,*giac::at_inv);
			//  tex support has been disabled!
			s_ = ge.print(contextptr);
			// translate to tex? set do_tex to true
		}

		//}
	}
	if (s_.size() > 512)
		s_ = s_.substr(0, 509) + "...";

	std::cout << s_ << endl;

	// char* edit_line = (char*)Console_GetEditLine();
	// Console_Output((const unsigned char*)s_.c_str());

	// return ge;
}
  
#endif

#include <string.h>
#include "k_defs.h"

extern int lang;

namespace giac {
extern logo_turtle &turtle();
extern std::vector<logo_turtle> &turtle_stack();
extern int confirm(const char *msg1, const char *msg2, bool acexit = false);
}

namespace xcas {
extern int Console_Init(const giac::context *contextptr);
extern int Console_Disp(int redraw_mode, const giac::context *contextptr);
extern char *Console_GetLine(const giac::context *contextptr);
extern int Console_Output(const char *str);
extern int Console_NewLine(int pre_line_type, int pre_line_readonly);
extern int restore_session(const char *fname, const giac::context *contextptr);
extern void save_session(const giac::context *contextptr);
extern void run(const char *s, int do_logo_graph_eqw, const giac::context *contextptr);
}

extern "C" {
extern void SetQuitHandler(void (*callback)(void));
extern char keyStatus;
extern int rshift;
extern void flush_indBit(void);
}

static void existos_quit_save_session(void) {
    if (contextptr != NULL) {
        xcas::save_session(contextptr);
    }
}

/*
 * ExistOS wrapper replacing precompiled libkcasgui's kcas_main():
 * Upstream HP39 kcas_main() mistakenly showed confirm("memory error","") and entered
 * an infinite GetKey() loop whenever Console_GetLine() returned NULL (which is the
 * normal return value when quitting via HOME menu / KEY_CTRL_MENU or KEY_SHUTDOWN).
 */
extern "C" void giac_ensure_slab_init(void) {
    if (giac::tab16 == NULL) {
        size_t rambase = 0x02000000U + 4096U; /* 4 KB reserved for screen_1bpp */
        giac::tab16 = (giac::four_int *)rambase;
        giac::tab24 = (giac::six_int *)((size_t)giac::tab16 + 4096U);
        giac::tab48 = (giac::twelve_int *)((size_t)giac::tab24 + 16U * 32U * 24U);
    }
}

static int existos_kcas_main(void) {
    giac_ensure_slab_init();

    SetQuitHandler(existos_quit_save_session);

    giac::turtle();
    giac::turtle_stack();

    giac::context ct;
    contextptr = &ct;
    xcas::Console_Init(contextptr);
    giac::_srand(giac::vecteur(0), contextptr);
    xcas::restore_session("session", contextptr);
    xcas::Console_Disp(1, contextptr);
    lang = 0;

    for (;;) {
        char *expr = xcas::Console_GetLine(contextptr);
        if (expr == NULL) {
            vGL_clearArea(0, 0, VIR_LCD_PIX_W, VIR_LCD_PIX_H);
            vGL_putString(0, 0, "Quitting...", 0, 255, 16);
            vGL_putString(0, 16, "Waiting session save...", 0, 255, 16);
            vGL_FlushVScreen();
            xcas::save_session(contextptr);
            (void)ll_flash_sync();
            break;
        }
        if (strcmp(expr, "restart") == 0) {
            if (giac::confirm(lang ? "Effacer variables?" : "Clear variables?",
                              lang ? "F1: annul,  F6: confirmer" : "F1: cancel,  F6: confirm",
                              false) != KEY_CTRL_F6) {
                xcas::Console_Output(" cancelled");
                xcas::Console_NewLine(1 /* LINE_TYPE_OUTPUT */, 1);
                xcas::Console_Disp(1, contextptr);
                continue;
            }
        }
        if (strcmp(expr, "=>") == 0 || strcmp(expr, "=>\n") == 0) {
            xcas::save_session(contextptr);
            (void)ll_flash_sync();
            xcas::Console_Output("Session saved");
        } else {
            khicas_set_busy(true);
            xcas::run(expr, 7, contextptr);
            khicas_set_busy(false);
        }
        xcas::Console_NewLine(1 /* LINE_TYPE_OUTPUT */, 1);
        xcas::Console_Disp(1, contextptr);
    }

    SetQuitHandler(NULL);
    contextptr = NULL;
    return 0;
}

extern "C"{
extern volatile bool khicasRunning;
extern void kcas_timer_deinit(void);
extern void Bfile_CloseAll(void);
extern uint32_t getCurStackAdr(void);
#include "SystemFs.h"
//#include "filesystem/littlefs/lfs.h"
#include "SysConf.h"
 
    void testcpp() 
    {

		
		khicasRunning = true;

        if(vGL_Initialize())
        {
			khicasRunning=false;
          return;
        } 
/*
        tstrun("int(x)");
        tstrun("int(x^2)");
        tstrun("int(sin(x))");
        tstrun("diff(x^3*ln(x))");=
        tstrun("ilaplace(b/(s-A)^N,s,t)");
        tstrun("ilaplace(b/(s-3)^2,s,t)");
*/
    #if FS_TYPE == FS_FATFS
		FRESULT fr;
		fr = f_mkdir("/xcas");
        if(fr != FR_OK)
		{
			if(fr != FR_EXIST){
				std::cout << "Failed to create dir /xcas, " << fr << std::endl;
			}
		}
	#else
		lfs_t *fs = (lfs_t *)GetFsObj();
		int fr;
		fr = lfs_mkdir(fs, "/xcas");
		if(fr){
			if(fr != LFS_ERR_EXIST)
				std::cout << "Failed to create dir /xcas, " << fr << std::endl;
		}
		 
	#endif
		printf("KhiCAS STACK ADDR:%08lx\n", (unsigned long)getCurStackAdr() );

		existos_kcas_main();

		keyStatus = 0;
		rshift = 0;
		khicas_set_busy(false);
		khicasRunning = false;
		kcas_timer_deinit();
		vGL_DeInitialize();
		Bfile_CloseAll();

        /*
        context ct;
        contextptr=&ct;
        _srand(vecteur(0),contextptr);


        if (!contextptr)
        contextptr=new giac::context;*/

        
        //run("int(sin(x))\r\n", 7);

        //giac::caseval("int(sin(x))");

    }

}



// using namespace giac;
// using namespace std;


// extern "C"{


// #include <stdio.h>
// #include "sys_llapi.h"

// int system_checkCtrlC();



// char *giac_eval(char *s)
// {
//     const char *ret;
//     ret = giac::caseval(s);
//     return (char *)ret;
// }

// void testcpp() 
// {
//     unsigned int stime;
//     vx_var=identificateur("x");
//     cout << "test C++ STARTSTART" << endl;
//     //cout << pgcd(142,422) << endl;
    
//     //debug_infolevel = 3;


//     stime = ll_get_time_us()/1000;
//     cout << "( int(sqrt(2x*4)) ) Start Time:" << stime << endl;
//     cout << giac::caseval("int(sqrt(2x*4))")  <<endl;
//     cout << "Time:" << ll_get_time_us()/1000 - stime << endl;

    
//     stime = ll_get_time_us()/1000;
//     cout << "( int(sin(x)^2) ) Start Time:" << stime << endl;
//     cout << giac::caseval("int(sin(x)^2)")  <<endl;
//     cout << "Time:" << ll_get_time_us()/1000 - stime << endl;



//     stime = ll_get_time_us()/1000;
//     cout << "( texpand((cos(3*x)+cos(7*x))/cos(5*x)) ) Start Time:" << stime << endl;
//     cout << giac::caseval("texpand((cos(3*x)+cos(7*x))/cos(5*x))")  <<endl;
//     cout << "Time:" << ll_get_time_us()/1000 - stime << endl;
// /*
//     stime = ll_get_time_us()/1000;
//     cout << "( simplify(texpand((cos(3*x)+cos(7*x))/cos(5*x))) ) Start Time:" << stime << endl;
//     cout << giac::caseval("simplify(texpand((cos(3*x)+cos(7*x))/cos(5*x)))")  <<endl;
//     cout << "Time:" << ll_get_time_us()/1000 - stime << endl;

// */
//     cout << "test C++ 123456789" << endl;
 


// }


// }


// int giac::giac_checkCtrlC()
// {
//     /*
//     char key, press;
//     if(getKey(&key, &press))
//     {
//         if((key == KEY_ON) && (press == KEY_PRESS)){
//             return 1;
//         }
//     }*/
//     return 0;
// }


