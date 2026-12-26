#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif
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
    printf("\n\n\t\t1. Open New Account\n\t\t2. Update Info of Existing Account\n\t\t3. Make Transactions\n\t\t4. Details of Existing Account\n\t\t5. Delete Existing Account\n\t\t6. View Client List\n\t\t7. Exit\n\n\n\n\n\t\t Enter Your Choice: ");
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
        case 7:exit_app(); //Exit the program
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
//Main function that has the Welcome page to the program. Secured with aa Password that uses String Compare
int main(void)
{

    char pass[64], password[8]="kasacco";
    int i=0;
    printf("\n\n\t\t Welcome to Karugutu SACCO\n\n");
    printf("\n\n\t\t Enter Password to Login: ");
    if (read_token(pass, sizeof(pass)) != 0) { pass[0] = '\0'; }

    if (strcmp(pass,password)==0)
        {printf("\n\n\n\t\tPlease Wait");
        for(i=0;i<=5;i++)
        {
            printf(".");
        }
                clear_screen();
            menu();
        }
    else
        {   printf("\n\n\t\tYou Entered a Wrong Password!\a\a\a\n");
            login_try:
            printf("\n\n\t\tEnter 1 to Try Again and 0 to Exit: ");
            if (read_int(&main_exit) != 0) { main_exit = -1; }
            if (main_exit==1)
                    {

                        clear_screen();
                        main();
                    }

            else if (main_exit==0)
                {
                    clear_screen();
                    exit_app();
                }
            else
                {   if (feof(stdin)) exit_app();
                    printf("\nInvalid Choice!");
                            clear_screen();
                    goto login_try;
                }

        }
        return 0;
}
