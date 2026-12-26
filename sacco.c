#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "auth_crypto.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <time.h>
#include <unistd.h>
#endif

#define PASSWORD_FILE "password.dat"
#define MIN_PASSWORD_LEN 8
#define MAX_PASSWORD_LEN 127
#define MAX_LOGIN_ATTEMPTS 3
#define MIN_AUTH_ITERATIONS 10000u
#define MAX_AUTH_ITERATIONS 5000000u
//Used to exit the banking system
int main_exit;
//Structures that hold all the variables needed in the program
struct date
{
    int month, day, year;

};

struct
{

    char name[60];
    int acc_no,age;
    char address[60];
    char citizenship[15];
    double phone;
    char acc_type[10];
    float amt;
    struct date dob;
    struct date deposit;
    struct date withdraw;

    }add,upd,check,rem,transaction;

//Calculating the Interest for Clients with Saving, Fixed1, Fixed2, Fixed3.
float interest(float t,float amount,int rate)
{
    float SI;
    SI=(rate*t*amount)/100.0;
    return (SI);

}
// Forward declarations
static void clear_screen(void);
static int str_casecmp(const char *a, const char *b);
static void exit_app(void);
void menu(void);
void new_acc(void);
void edit(void);
void transact(void);
void see(void);
void erase(void);
void view_list(void);
static void change_password(void);
static int setup_password(void);
static int verify_password(const char *password);
static int save_password_hash(const char *password);
static int read_password(const char *prompt, char *buf, size_t size);
static void delay_after_failure(void);

// Clear screen using Ansi escape sequence when stdout is an interactive terminal
static void clear_screen(void)
{
#if defined(_WIN32)
    int is_tty = _isatty(_fileno(stdout));
#else
    int is_tty = isatty(fileno(stdout));
#endif
    if (is_tty)
    {
        fputs("\033[H\033[J", stdout);
        fflush(stdout);
    }
}

// Portable case-insensitive string comparison
static int str_casecmp(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0')
    {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb)
            return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

// Exit application cleanly
static void exit_app(void)
{
    printf("\n\n\t\tThank you for using Karugutu Sacco.\n\n");
    exit(0);
}

// Consume remaining characters on the current input line
static void discard_line(void)
{
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF)
    {
    }
}

// Read a bounded line from stdin; returns 0 on success, -1 on end of file, -2 on overflow
static int read_line(char *buf, size_t size)
{
    size_t len;
    if (size == 0)
        return -2;
    if (fgets(buf, (int)size, stdin) == NULL)
        return -1;
    len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n')
    {
        buf[--len] = '\0';
    }
    else if (!feof(stdin))
    {
        discard_line();
        buf[0] = '\0';
        return -2;
    }
    while (len > 0 && buf[len - 1] == '\r')
    {
        buf[--len] = '\0';
    }
    return 0;
}

// Read a bounded single-token string with no internal whitespace
static int read_token(char *buf, size_t size)
{
    char *start;
    char *end;
    int rc = read_line(buf, size);
    if (rc != 0)
        return rc;
    start = buf;
    while (*start != '\0' && isspace((unsigned char)*start))
        start++;
    if (*start == '\0')
    {
        buf[0] = '\0';
        return -3;
    }
    end = start + strlen(start);
    while (end > start && isspace((unsigned char)*(end - 1)))
        end--;
    *end = '\0';
    if (start != buf)
        memmove(buf, start, (size_t)(end - start) + 1);
    for (char *p = buf; *p != '\0'; p++)
    {
        if (isspace((unsigned char)*p))
            return -3;
    }
    return 0;
}

// Read and strictly parse a signed int from a line
static int read_int(int *out)
{
    char buf[64];
    char *end = NULL;
    long val;
    if (read_line(buf, sizeof(buf)) != 0)
        return -1;
    errno = 0;
    val = strtol(buf, &end, 10);
    if (errno != 0 || end == buf)
        return -1;
    while (*end != '\0' && isspace((unsigned char)*end))
        end++;
    if (*end != '\0' || val < INT_MIN || val > INT_MAX)
        return -1;
    *out = (int)val;
    return 0;
}

// Read and strictly parse a finite double from a line
static int read_double(double *out)
{
    char buf[64];
    char *end = NULL;
    double val;
    if (read_line(buf, sizeof(buf)) != 0)
        return -1;
    errno = 0;
    val = strtod(buf, &end);
    if (errno != 0 || end == buf || !isfinite(val))
        return -1;
    while (*end != '\0' && isspace((unsigned char)*end))
        end++;
    if (*end != '\0')
        return -1;
    *out = val;
    return 0;
}

// Read and strictly parse a finite float from a line
static int read_float(float *out)
{
    double val;
    if (read_double(&val) != 0)
        return -1;
    if (val < -(double)FLT_MAX || val > (double)FLT_MAX)
        return -1;
    *out = (float)val;
    return 0;
}

// Read and parse a m/d/y date strictly from a bounded line
static int read_date(int *month, int *day, int *year)
{
    char buf[64];
    char *p;
    char *end = NULL;
    long parts[3];
    if (read_line(buf, sizeof(buf)) != 0)
        return -1;
    p = buf;
    for (int idx = 0; idx < 3; idx++)
    {
        errno = 0;
        parts[idx] = strtol(p, &end, 10);
        if (errno != 0 || end == p || parts[idx] < INT_MIN || parts[idx] > INT_MAX)
            return -1;
        p = end;
        if (idx < 2)
        {
            if (*p != '/')
                return -1;
            p++;
        }
    }
    while (*p != '\0' && isspace((unsigned char)*p))
        p++;
    if (*p != '\0')
        return -1;
    *month = (int)parts[0];
    *day = (int)parts[1];
    *year = (int)parts[2];
    return 0;
}
//the Menu function with all available options to run this program. Using the Switch Statement
void menu(void)
{   int choice;
    clear_screen();
    printf("\n\n\t KARUGUTU SAVINGS AND CREDIT COOPERATIVE SOCIETY");
    printf("\n\n\n\t\t Account Management System");
    printf("\n\n\n\t\t\t Main Menu");
    printf("\n\n\t\t1. Open New Account\n\t\t2. Update Info of Existing Account\n\t\t3. Make Transactions\n\t\t4. Details of Existing Account\n\t\t5. Delete Existing Account\n\t\t6. View Client List\n\t\t7. Change Password\n\t\t8. Exit\n\n\n\n\n\t\t Enter Your Choice: ");
    if (read_int(&choice) != 0) { choice = -1; }

    clear_screen();
    switch(choice)
    {
        case 1:new_acc(); //Opening a New Account
        break;
        case 2:edit(); //Modifying an Existing Account
        break;
        case 3:transact(); //Make Transactions
        break;
        case 4:see(); //View Details of a Client
        break;
        case 5:erase(); //Delete An Existing Account
        break;
        case 6:view_list(); //View List of All Clients
        break;
        case 7:change_password(); //Change system password
        break;
        case 8:exit_app(); //Exit the program
        break;

    }

}
/*Opening New Accounts with information being stored using a File Pointer *ptr to record.dat
The User is required to feed in all the information needed to Open an  Account*/
void new_acc(void)
{
    FILE *ptr;

    ptr=fopen("record.dat","a+");
    account_no:
    clear_screen();
    printf("\t\t\tCreate a New Sacco Account");
    printf("\n\n\nEnter Current Date (MM/DD/YYYY): ");
    if (read_date(&add.deposit.month, &add.deposit.day, &add.deposit.year) != 0) { fclose(ptr); return; }
    printf("\nEnter Account Number: ");
    if (read_int(&check.acc_no) != 0) { fclose(ptr); return; }
    while(fscanf(ptr,"%d %59s %d/%d/%d %d %59s %14s %lf %9s %f %d/%d/%d\n",&add.acc_no,add.name,&add.dob.month,&add.dob.day,&add.dob.year,&add.age,add.address,add.citizenship,&add.phone,add.acc_type,&add.amt,&add.deposit.month,&add.deposit.day,&add.deposit.year)==14)
    {
        if (check.acc_no==add.acc_no)
            {printf("Account No. Already in Use!");
                goto account_no;

            }
    }
    add.acc_no=check.acc_no;
        printf("\nEnter Name: ");
    if (read_token(add.name, sizeof(add.name)) != 0) { fclose(ptr); return; }
    printf("\nEnter Date of Birth (MM/DD/YYYY): ");
    if (read_date(&add.dob.month, &add.dob.day, &add.dob.year) != 0) { fclose(ptr); return; }
    printf("\nEnter Age: ");
    if (read_int(&add.age) != 0) { fclose(ptr); return; }
    printf("\nEnter Address: ");
    if (read_token(add.address, sizeof(add.address)) != 0) { fclose(ptr); return; }
    printf("\nEnter Citizenship Number: ");
    if (read_token(add.citizenship, sizeof(add.citizenship)) != 0) { fclose(ptr); return; }
    printf("\nEnter Phone Number: ");
    if (read_double(&add.phone) != 0) { fclose(ptr); return; }
    printf("\nEnter Amount to Deposit (UGX): ");
    if (read_float(&add.amt) != 0) { fclose(ptr); return; }
    printf("\nType of Account:\n\t Saving\n\t Current\n\t Fixed1 (for 1 Year)\n\t Fixed2 (for 2 Years)\n\t Fixed3 (for 3 Years)\n\n\tEnter Your Choice: ");
    if (read_token(add.acc_type, sizeof(add.acc_type)) != 0) { fclose(ptr); return; }

        fprintf(ptr,"%d %s %d/%d/%d %d %s %s %lf %s %f %d/%d/%d\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,add.phone,add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);


    fclose(ptr);
    printf("\nAccount Created Successfully!");
    add_invalid:
    printf("\n\n\n\t\tEnter 1 to go to Main Menu and 0 to Exit: ");
    if (read_int(&main_exit) != 0) { main_exit = -1; }
    clear_screen();
    if (main_exit==1)
        menu();
    else if(main_exit==0)
            exit_app();
    else
        {
            printf("\nInvalid!\a");
            goto add_invalid;
        }
}
/*Modifying of Existing Accounts. Only the Address or Phone Number of an Existing Account can be Updated.
The updated Information is stored in  a new file called new.dat*/
void edit(void)
{
    int choice,test=0;
    FILE *old,*newrec;
    old=fopen("record.dat","r");
    newrec=fopen("new.dat","w");

    printf("\nEnter the Account No. of the Client whose Info you want to change: ");
    if (read_int(&upd.acc_no) != 0) { fclose(old); fclose(newrec); return; }
    while(fscanf(old,"%d %59s %d/%d/%d %d %59s %14s %lf %9s %f %d/%d/%d",&add.acc_no,add.name,&add.dob.month,&add.dob.day,&add.dob.year,&add.age,add.address,add.citizenship,&add.phone,add.acc_type,&add.amt,&add.deposit.month,&add.deposit.day,&add.deposit.year)==14)
    {
        if (add.acc_no==upd.acc_no)
        {   test=1;
            printf("\nWhich Information do you want to Change? \n1. Address\n2. Phone Number \n\nEnter Your Choice: ");
            if (read_int(&choice) != 0) { choice = -1; }
            clear_screen();
            if(choice==1)
                {printf("Enter New Address: ");
                if (read_token(upd.address, sizeof(upd.address)) != 0) { upd.address[0] = '\0'; }
                fprintf(newrec,"%d %s %d/%d/%d %d %s %s %lf %s %f %d/%d/%d\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,upd.address,add.citizenship,add.phone,add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);
                clear_screen();
                printf("Changes Saved!");
                }
            else if(choice==2)
                {
                    printf("Enter New Phone Number: ");
                if (read_double(&upd.phone) != 0) { upd.phone = 0; }
                fprintf(newrec,"%d %s %d/%d/%d %d %s %s %lf %s %f %d/%d/%d\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,upd.phone,add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);
                clear_screen();
                printf("Changes Saved!");
                }

        }
        else
            fprintf(newrec,"%d %s %d/%d/%d %d %s %s %lf %s %f %d/%d/%d\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,add.phone,add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);
    }
    fclose(old);
    fclose(newrec);
    remove("record.dat");
    rename("new.dat","record.dat");

if(test!=1)
        {   clear_screen();
            printf("\nRecord not Found!\a\a\a");
            edit_invalid:
              printf("\nEnter 0 to Try Again, 1 to return to Main Menu and 2 to Exit: ");
              if (read_int(&main_exit) != 0) { main_exit = -1; }
              clear_screen();
                 if (main_exit==1)

                    menu();
                else if (main_exit==2)
                    exit_app();
                else if(main_exit==0)
                    edit();
                else
                    {printf("\nInvalid!\a");
                    goto edit_invalid;}
        }
    else
        {printf("\n\n\nEnter 1 to go to Main Menu and 0 to Exit: ");
        if (read_int(&main_exit) != 0) { main_exit = -1; }
        clear_screen();
        if (main_exit==1)
            menu();
        else
            exit_app();
        }
}
/*Make transactions 
Deposit and Withdraw from Saving and Current Accounts.
Can't withdraw from fixed accounts*/
void transact(void)
{   int choice,test=0;
    FILE *old,*newrec;
    old=fopen("record.dat","r");
    newrec=fopen("new.dat","w");

        printf("Enter the Account No. of the Client: ");
    if (read_int(&transaction.acc_no) != 0) { fclose(old); fclose(newrec); return; }
    while (fscanf(old,"%d %59s %d/%d/%d %d %59s %14s %lf %9s %f %d/%d/%d",&add.acc_no,add.name,&add.dob.month,&add.dob.day,&add.dob.year,&add.age,add.address,add.citizenship,&add.phone,add.acc_type,&add.amt,&add.deposit.month,&add.deposit.day,&add.deposit.year)==14)
   {

            if(add.acc_no==transaction.acc_no)
            {   test=1;
                if(str_casecmp(add.acc_type,"Fixed1")==0||str_casecmp(add.acc_type,"Fixed2")==0||str_casecmp(add.acc_type,"Fixed3")==0)
                {
                    printf("\a\a\a\n\nYou Cannot Deposit or Withdraw Cash on Fixed Accounts!");
                            clear_screen();
                    menu();

                }
                printf("\n\nDo you want to\n1. Deposit\n2. Withdraw \n\nEnter Your Choice: ");
                if (read_int(&choice) != 0) { choice = -1; }
                if (choice==1)
                {
                    printf("Enter the Amount you want to Deposit (UGX): ");
                    if (read_float(&transaction.amt) != 0) { transaction.amt = 0; }
                    add.amt+=transaction.amt;
                    fprintf(newrec,"%d %s %d/%d/%d %d %s %s %lf %s %f %d/%d/%d\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,add.phone,add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);
                    printf("\n\nDeposited Successful");
                }
                else
                {
                    printf("Enter the Amount you want to Withdraw (UGX): ");
                    if (read_float(&transaction.amt) != 0) { transaction.amt = 0; }
                    add.amt-=transaction.amt;
                    fprintf(newrec,"%d %s %d/%d/%d %d %s %s %lf %s %f %d/%d/%d\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,add.phone,add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);
                    printf("\n\nWithdraw Successful!");
                }

            }
            else
            {
               fprintf(newrec,"%d %s %d/%d/%d %d %s %s %lf %s %f %d/%d/%d\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,add.phone,add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);
            }
   }
   fclose(old);
   fclose(newrec);
   remove("record.dat");
   rename("new.dat","record.dat");
   if(test!=1)
   {
       printf("\n\nRecord not found!!");
       transact_invalid:
      printf("\n\n\nEnter 0 to try again, 1 to return to Main Menu and 2 to Exit: ");
      if (read_int(&main_exit) != 0) { main_exit = -1; }
      clear_screen();
      if (main_exit==0)
        transact();
    else if (main_exit==1)
        menu();
    else if (main_exit==2)
        exit_app();
    else
    {
        printf("\nInvalid!");
        goto transact_invalid;
    }

   }
   else
   {
       printf("\nEnter 1 to go to the Main Menu and 0 to Exit: ");
        if (read_int(&main_exit) != 0) { main_exit = -1; }
        clear_screen();
        if (main_exit==1)
            menu();
        else
            exit_app();
   }

}
//Function to view the details of an individual client. You can check using an Account Number or Name
void see(void)
{
    FILE *ptr;
    int test=0,rate;
    int choice;
    float time;
    float intrst;
    ptr=fopen("record.dat","r");
    printf("Do you want to check by\n1. Account No.\n2. Name\nEnter Your Choice: ");
    if (read_int(&choice) != 0) { choice = -1; }
    if (choice==1)
    {   printf("Enter the Account No.: ");
        if (read_int(&check.acc_no) != 0) { fclose(ptr); return; }

        while (fscanf(ptr,"%d %59s %d/%d/%d %d %59s %14s %lf %9s %f %d/%d/%d",&add.acc_no,add.name,&add.dob.month,&add.dob.day,&add.dob.year,&add.age,add.address,add.citizenship,&add.phone,add.acc_type,&add.amt,&add.deposit.month,&add.deposit.day,&add.deposit.year)==14)
        {
            if(add.acc_no==check.acc_no)
            {   clear_screen();
                test=1;

                printf("\nAccount No.: %d\nName: %s\nDate of Birth: %d/%d/%d\nAge: %d\nAddress: %s\nCitizenship No: %s\nPhone Number: %.0lf\nType Of Account: %s\nAmount deposited(UGX): %.2f\nDate Of Deposit: %d/%d/%d\n\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,add.phone,
                add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);
                if(str_casecmp(add.acc_type,"Fixed1")==0)
                    {
                        time=1.0;
                        rate=9;
                        intrst=interest(time,add.amt,rate);
                        printf("\n\nYou will get (UGX) %.2f as Interest on %d/%d/%d",intrst,add.deposit.month,add.deposit.day,add.deposit.year+1);
                    }
                else if(str_casecmp(add.acc_type,"Fixed2")==0)
                    {
                        time=2.0;
                        rate=11;
                        intrst=interest(time,add.amt,rate);
                        printf("\n\nYou will get (UGX) %.2f as Interest on %d/%d/%d",intrst,add.deposit.month,add.deposit.day,add.deposit.year+2);

                    }
                else if(str_casecmp(add.acc_type,"Fixed3")==0)
                    {
                        time=3.0;
                        rate=13;
                        intrst=interest(time,add.amt,rate);
                        printf("\n\nYou will get UGX %.2f as Interest on %d/%d/%d",intrst,add.deposit.month,add.deposit.day,add.deposit.year+3);

                    }
                 else if(str_casecmp(add.acc_type,"Saving")==0)
                    {
                        time=(1.0/12.0);
                        rate=8;
                        intrst=interest(time,add.amt,rate);
                        printf("\n\nYou will get UGX %.2f as Interest on %d of every month",intrst,add.deposit.day);

                     }
                 else if(str_casecmp(add.acc_type,"Current")==0)
                     {

                        printf("\n\nYou will get no Interest\a\a");

                     }

            }
        }
    }
    else if (choice==2)
    {   printf("Enter Name: ");
        if (read_token(check.name, sizeof(check.name)) != 0) { fclose(ptr); return; }
        while (fscanf(ptr,"%d %59s %d/%d/%d %d %59s %14s %lf %9s %f %d/%d/%d",&add.acc_no,add.name,&add.dob.month,&add.dob.day,&add.dob.year,&add.age,add.address,add.citizenship,&add.phone,add.acc_type,&add.amt,&add.deposit.month,&add.deposit.day,&add.deposit.year)==14)
        {
            if(str_casecmp(add.name,check.name)==0)
            {   clear_screen();
                test=1;
                printf("\nAccount No.: %d\nName: %s\nDate of Birth: %d/%d/%d \nAge:%d \nAddress: %s \nCitizenship No: %s \nPhone Number: %.0lf \nType Of Account: %s \nAmount deposited (UGX): %.2f \nDate Of Deposit: %d/%d/%d\n\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,add.phone,
                add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);
                if(str_casecmp(add.acc_type,"Fixed1")==0)
                    {
                        time=1.0;
                        rate=9;
                        intrst=interest(time,add.amt,rate);
                        printf("\n\nYou will get (UGX) %.2f as interest on %d/%d/%d",intrst,add.deposit.month,add.deposit.day,add.deposit.year+1);
                    }
                else if(str_casecmp(add.acc_type,"Fixed2")==0)
                    {
                        time=2.0;
                        rate=11;
                        intrst=interest(time,add.amt,rate);
                        printf("\n\nYou will get (UGX) %.2f as interest on %d/%d/%d",intrst,add.deposit.month,add.deposit.day,add.deposit.year+2);

                    }
                else if(str_casecmp(add.acc_type,"Fixed3")==0)
                    {
                        time=3.0;
                        rate=13;
                        intrst=interest(time,add.amt,rate);
                        printf("\n\nYou will get (UGX) %.2f as Interest on %d/%d/%d",intrst,add.deposit.month,add.deposit.day,add.deposit.year+3);

                    }
                 else if(str_casecmp(add.acc_type,"Saving")==0)
                    {
                        time=(1.0/12.0);
                        rate=8;
                        intrst=interest(time,add.amt,rate);
                        printf("\n\nYou will get (UGX) %.2f as Interest on %d of every month",intrst,add.deposit.day);

                     }
                 else if(str_casecmp(add.acc_type,"Current")==0)
                    {

                        printf("\n\nYou will get no Interest\a\a");

                     }

            }
        }
    }


    fclose(ptr);
     if(test!=1)
        {   clear_screen();
            printf("\nRecord not Found!!\a\a\a");
            see_invalid:
              printf("\nEnter 0 to Try Again, 1 to return to Main Menu and 2 to Exit: ");
              if (read_int(&main_exit) != 0) { main_exit = -1; }
              clear_screen();
                 if (main_exit==1)
                    menu();
                else if (main_exit==2)
                    exit_app();
                else if(main_exit==0)
                    see();
                else
                    {
                        clear_screen();
                        printf("\nInvalid!\a");
                        goto see_invalid;
                    }
        }
    else
        {printf("\nEnter 1 to go to Main Menu and 0 to Exit: ");
        if (read_int(&main_exit) != 0) { main_exit = -1; }}
        if (main_exit==1)
        {
            clear_screen();
            menu();
        }

        else
           {

             clear_screen();
            exit_app();
            }

}
//Function to Delete an Account from the program that is stored in files
void erase(void)
{
    FILE *old,*newrec;
    int test=0;
    old=fopen("record.dat","r");
    newrec=fopen("new.dat","w");
    printf("Enter the Account No. of the Client you want to Delete: ");
    if (read_int(&rem.acc_no) != 0) { fclose(old); fclose(newrec); return; }
    while (fscanf(old,"%d %59s %d/%d/%d %d %59s %14s %lf %9s %f %d/%d/%d",&add.acc_no,add.name,&add.dob.month,&add.dob.day,&add.dob.year,&add.age,add.address,add.citizenship,&add.phone,add.acc_type,&add.amt,&add.deposit.month,&add.deposit.day,&add.deposit.year)==14)
   {
        if(add.acc_no!=rem.acc_no)
            fprintf(newrec,"%d %s %d/%d/%d %d %s %s %lf %s %f %d/%d/%d\n",add.acc_no,add.name,add.dob.month,add.dob.day,add.dob.year,add.age,add.address,add.citizenship,add.phone,add.acc_type,add.amt,add.deposit.month,add.deposit.day,add.deposit.year);

        else
            {
                test++;
                printf("\nRecord Deleted Successfully!\n");
            }
   }
   fclose(old);
   fclose(newrec);
   remove("record.dat");
   rename("new.dat","record.dat");
   if(test==0)
        {
            printf("\nRecord not Found!\a\a\a");
            erase_invalid:
              printf("\nEnter 0 to Try Again, 1 to return to Main Menu and 2 to Exit: ");
              if (read_int(&main_exit) != 0) { main_exit = -1; }

                 if (main_exit==1)
                    menu();
                else if (main_exit==2)
                    exit_app();
                else if(main_exit==0)
                    erase();
                else
                    {printf("\nInvalid!\a");
                    goto erase_invalid;}
        }
    else
        {
            printf("\nEnter 1 to go to the Main Menu and 0 to Exit: ");
            if (read_int(&main_exit) != 0) { main_exit = -1; }
            clear_screen();
        if (main_exit==1)
            menu();
        else
            exit_app();
        }

}
//Function to View the list of clients at the Sacco
void view_list(void)
{
    FILE *view;
    view=fopen("record.dat","r");
    int test=0;
    clear_screen();
    printf("\nAccount No. \t\tName \t\tAddress \t\tPhone \n");

    while(fscanf(view,"%d %59s %d/%d/%d %d %59s %14s %lf %9s %f %d/%d/%d",&add.acc_no,add.name,&add.dob.month,&add.dob.day,&add.dob.year,&add.age,add.address,add.citizenship,&add.phone,add.acc_type,&add.amt,&add.deposit.month,&add.deposit.day,&add.deposit.year)==14)
       {
           printf("\n%6d\t\t %10s\t\t%10s\t\t%.0lf",add.acc_no,add.name,add.address,add.phone);
           test++;
       }

    fclose(view);
    if (test==0)
        {   clear_screen();
            printf("\nNo Records!\n");}

    view_list_invalid:
     printf("\n\nEnter 1 to go to the Main Menu and 0 to Exit: ");
        if (read_int(&main_exit) != 0) { main_exit = -1; }
        clear_screen();
        if (main_exit==1)
            menu();
        else if(main_exit==0)
            exit_app();
        else
        {
            printf("\nInvalid!\a");
            goto view_list_invalid;
        }
}
// Read a password without echoing characters on interactive terminals
static int read_password(const char *prompt, char *buf, size_t size)
{
    int rc;
#if defined(_WIN32)
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    int restore = 0;
    printf("%s", prompt);
    fflush(stdout);
    if (_isatty(_fileno(stdin)) && GetConsoleMode(hin, &mode))
    {
        SetConsoleMode(hin, mode & ~(DWORD)ENABLE_ECHO_INPUT);
        restore = 1;
    }
    rc = read_line(buf, size);
    if (restore)
    {
        SetConsoleMode(hin, mode);
        putchar('\n');
        fflush(stdout);
    }
#else
    struct termios oldt;
    int restore = 0;
    printf("%s", prompt);
    fflush(stdout);
    if (isatty(fileno(stdin)) && tcgetattr(fileno(stdin), &oldt) == 0)
    {
        struct termios newt = oldt;
        newt.c_lflag &= (tcflag_t)~ECHO;
        if (tcsetattr(fileno(stdin), TCSANOW, &newt) == 0)
            restore = 1;
    }
    rc = read_line(buf, size);
    if (restore)
    {
        tcsetattr(fileno(stdin), TCSANOW, &oldt);
        putchar('\n');
        fflush(stdout);
    }
#endif
    return rc;
}

// Delay briefly after a failed interactive login attempt
static void delay_after_failure(void)
{
#if defined(_WIN32)
    if (_isatty(_fileno(stdin)))
        Sleep(1000);
#else
    if (isatty(fileno(stdin)))
    {
        struct timespec ts;
        ts.tv_sec = 1;
        ts.tv_nsec = 0;
        nanosleep(&ts, NULL);
    }
#endif
}

// Hash password with random salt and save to password file with owner-only permissions
static int save_password_hash(const char *password)
{
    uint8_t salt[AUTH_SALT_LEN];
    uint8_t hash[AUTH_SHA256_LEN];
    char salt_hex[AUTH_SALT_LEN * 2 + 1];
    char hash_hex[AUTH_SHA256_LEN * 2 + 1];
    FILE *fp = NULL;
    int fd;
    int ok = -1;

    if (auth_random_bytes(salt, sizeof(salt)) != 0)
        return -1;
    auth_pbkdf2_hmac_sha256((const uint8_t *)password, strlen(password),
                            salt, sizeof(salt),
                            AUTH_DEFAULT_ITERATIONS,
                            hash, sizeof(hash));
    auth_bytes_to_hex(salt, sizeof(salt), salt_hex);
    auth_bytes_to_hex(hash, sizeof(hash), hash_hex);

#if defined(_WIN32)
    fp = fopen(PASSWORD_FILE, "w");
    (void)fd;
#else
    fd = open(PASSWORD_FILE, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
    if (fd >= 0)
    {
        (void)fchmod(fd, S_IRUSR | S_IWUSR);
        fp = fdopen(fd, "w");
        if (fp == NULL)
            close(fd);
    }
#endif
    if (fp != NULL)
    {
        if (fprintf(fp, "v1:%u:%s:%s\n", AUTH_DEFAULT_ITERATIONS, salt_hex, hash_hex) > 0 &&
            fflush(fp) == 0)
        {
            ok = 0;
        }
        if (fclose(fp) != 0)
            ok = -1;
    }

    auth_secure_zero(salt, sizeof(salt));
    auth_secure_zero(hash, sizeof(hash));
    auth_secure_zero(salt_hex, sizeof(salt_hex));
    auth_secure_zero(hash_hex, sizeof(hash_hex));
    return ok;
}

// Verify password against stored salted hash using constant-time comparison
// Returns 1 on match, 0 on mismatch, -1 on missing or corrupt password file
static int verify_password(const char *password)
{
    char line[256];
    char *p1;
    char *p2;
    char *p3;
    char *end = NULL;
    unsigned long iter_ul;
    uint8_t salt[AUTH_SALT_LEN];
    uint8_t stored[AUTH_SHA256_LEN];
    uint8_t derived[AUTH_SHA256_LEN];
    FILE *fp = fopen(PASSWORD_FILE, "r");
    size_t len;
    int result = -1;

    if (fp == NULL)
        return -1;
    if (fgets(line, (int)sizeof(line), fp) == NULL)
    {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
        line[--len] = '\0';

    if (strncmp(line, "v1:", 3) != 0)
        goto cleanup;

    p1 = line + 3;
    p2 = strchr(p1, ':');
    if (p2 == NULL)
        goto cleanup;
    *p2++ = '\0';
    p3 = strchr(p2, ':');
    if (p3 == NULL)
        goto cleanup;
    *p3++ = '\0';

    errno = 0;
    iter_ul = strtoul(p1, &end, 10);
    if (errno != 0 || end == p1 || *end != '\0' ||
        iter_ul < MIN_AUTH_ITERATIONS || iter_ul > MAX_AUTH_ITERATIONS)
    {
        goto cleanup;
    }
    if (auth_hex_to_bytes(p2, salt, sizeof(salt)) != 0 ||
        auth_hex_to_bytes(p3, stored, sizeof(stored)) != 0)
    {
        goto cleanup;
    }

    auth_pbkdf2_hmac_sha256((const uint8_t *)password, strlen(password),
                            salt, sizeof(salt),
                            (uint32_t)iter_ul,
                            derived, sizeof(derived));
    result = auth_ct_mem_equal(derived, stored, sizeof(stored)) ? 1 : 0;

cleanup:
    auth_secure_zero(line, sizeof(line));
    auth_secure_zero(salt, sizeof(salt));
    auth_secure_zero(stored, sizeof(stored));
    auth_secure_zero(derived, sizeof(derived));
    return result;
}

// Prompt user to create and confirm a new password
static int setup_password(void)
{
    char p1[MAX_PASSWORD_LEN + 1];
    char p2[MAX_PASSWORD_LEN + 1];
    int ok = -1;

    for (int attempt = 0; attempt < MAX_LOGIN_ATTEMPTS; attempt++)
    {
        int rc1 = read_password("\nEnter new password (minimum 8 characters): ", p1, sizeof(p1));
        if (rc1 == -1)
            break;
        if (rc1 != 0 || strlen(p1) < MIN_PASSWORD_LEN)
        {
            printf("\nPassword must be between %d and %d characters.\n",
                   MIN_PASSWORD_LEN, MAX_PASSWORD_LEN);
            auth_secure_zero(p1, sizeof(p1));
            continue;
        }
        int rc2 = read_password("Confirm new password: ", p2, sizeof(p2));
        if (rc2 == -1)
            break;
        if (rc2 != 0 || strcmp(p1, p2) != 0)
        {
            printf("\nPasswords do not match. Please try again.\n");
            auth_secure_zero(p1, sizeof(p1));
            auth_secure_zero(p2, sizeof(p2));
            continue;
        }
        if (save_password_hash(p1) == 0)
        {
            printf("\nPassword saved securely.\n");
            ok = 0;
        }
        else
        {
            printf("\nError saving password file.\n");
        }
        break;
    }

    auth_secure_zero(p1, sizeof(p1));
    auth_secure_zero(p2, sizeof(p2));
    return ok;
}

// Menu handler to change the system password
static void change_password(void)
{
    char current[MAX_PASSWORD_LEN + 1];
    int rc = read_password("\nEnter current password: ", current, sizeof(current));
    if (rc != 0)
    {
        auth_secure_zero(current, sizeof(current));
        printf("\nInvalid input.\n");
    }
    else
    {
        int ok = verify_password(current);
        auth_secure_zero(current, sizeof(current));
        if (ok != 1)
        {
            printf("\nCurrent password is incorrect.\n");
        }
        else if (setup_password() != 0)
        {
            printf("\nPassword was not changed.\n");
        }
    }
    menu();
}

// Main entry point handling first-run password setup and rate-limited login
int main(void)
{
    FILE *check_fp = fopen(PASSWORD_FILE, "r");
    char pass[MAX_PASSWORD_LEN + 1];

    printf("\n\n\t\t Welcome to Karugutu Sacco\n\n");
    if (check_fp == NULL)
    {
        printf("\tFirst-time setup: create a system password.\n");
        if (setup_password() != 0)
        {
            fprintf(stderr, "Setup cancelled or failed.\n");
            return 1;
        }
        clear_screen();
        menu();
        return 0;
    }
    fclose(check_fp);

    for (int attempt = 1; attempt <= MAX_LOGIN_ATTEMPTS; attempt++)
    {
        int rc = read_password("\n\t\t Enter password to login: ", pass, sizeof(pass));
        if (rc == -1)
        {
            auth_secure_zero(pass, sizeof(pass));
            return 1;
        }
        int ok = (rc == 0) ? verify_password(pass) : 0;
        auth_secure_zero(pass, sizeof(pass));

        if (ok == 1)
        {
            clear_screen();
            menu();
            return 0;
        }
        if (ok == -1)
        {
            fprintf(stderr, "\nPassword file is missing or unreadable.\n");
            return 1;
        }
        printf("\n\t\tWrong password (%d of %d).\n", attempt, MAX_LOGIN_ATTEMPTS);
        if (attempt < MAX_LOGIN_ATTEMPTS)
            delay_after_failure();
    }

    printf("\n\t\tToo many failed attempts. Exiting.\n");
    return 1;
}
